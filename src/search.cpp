#include "search.hpp"
#include "board.hpp"
#include "common.hpp"
#include "dbg_tools.hpp"
#include "evaluation.hpp"
#include "history.hpp"
#include "movegen.hpp"
#include "movepick.hpp"
#include "see.hpp"
#include "tb.hpp"
#include "tm.hpp"
#include "tuned.hpp"
#include "uci.hpp"
#include "util/log2.hpp"
#include "util/mem.hpp"
#include "util/types.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <iostream>
#include <iterator>
#include <limits>
#include <mutex>
#include <numeric>

namespace Clockwork {
namespace Search {
static Value mated_in(i32 ply) {
    return -VALUE_MATED + ply;
}

static Value tb_win_in(i32 ply) {
    return VALUE_TB_WIN - ply;
}

static Value tb_loss_in(i32 ply) {
    return -VALUE_TB_WIN + ply;
}

static i32 stat_bonus(Depth bonus_depth) {
    return std::min(tuned::stat_bonus_max, tuned::stat_bonus_quad * bonus_depth * bonus_depth / 16
                                             + tuned::stat_bonus_lin * bonus_depth
                                             - tuned::stat_bonus_sub);
}

static i32 stat_malus(Depth malus_depth) {
    return std::min(tuned::stat_malus_max, tuned::stat_malus_quad * malus_depth * malus_depth / 16
                                             + tuned::stat_malus_lin * malus_depth
                                             - tuned::stat_malus_sub);
}

Searcher::Searcher() {
    initialize(1);
}

Searcher::~Searcher() {
    exit();
}

void Searcher::set_position(const Position& root_position, const RepetitionInfo& repetition_info) {
    std::unique_lock lock_guard{mutex};

    for (auto& worker : m_workers) {
        worker->root_position   = root_position;
        worker->repetition_info = repetition_info;
    }
}

void Searcher::launch_search(SearchSettings settings_) {
    {
        std::unique_lock lock_guard{mutex};

        settings = settings_;
        tt.increment_age();

        init_root_moves(m_workers[0]->root_position, m_workers[0]->repetition_info);

        for (auto& worker : m_workers) {
            worker->prepare();
        }
    }
    idle_barrier->arrive_and_wait();
    started_barrier->arrive_and_wait();
}

void Searcher::stop_searching() {
    for (auto& worker : m_workers) {
        worker->set_stopped();
    }
}

void Searcher::wait() {
    // Wait for ability to acquire exclusive access to mutex.
    std::unique_lock lock_guard{mutex};
}

Value Searcher::wait_for_score() {
    // Make sure this is being used on only the main thread.
    if (m_workers.empty() || m_workers[0]->thread_type() != ThreadType::MAIN) {
        throw std::logic_error("wait_for_score can only be called from the main thread");
    }
    // Protect the read of root_score with a unique_lock.
    std::unique_lock lock_guard{mutex};
    // Return the final score from the main thread's search.
    return m_workers[0]->get_thread_data().root_score();
}

void Searcher::initialize(size_t thread_count) {
    if (m_workers.size() == thread_count) {
        return;
    }

    std::unique_lock lock_guard{mutex};

    if (!m_workers.empty()) {
        for (auto& worker : m_workers) {
            worker->exit();
        }
        idle_barrier->arrive_and_wait();
        m_workers.clear();
    }

    idle_barrier    = std::make_unique<std::barrier<>>(1 + thread_count);
    started_barrier = std::make_unique<std::barrier<>>(1 + thread_count);

    if (thread_count > 0) {
        m_workers.push_back(make_unique_huge_page<Worker>(*this, ThreadType::MAIN));
        for (size_t i = 1; i < thread_count; i++) {
            m_workers.push_back(make_unique_huge_page<Worker>(*this, ThreadType::SECONDARY));
        }
    }
}

void Searcher::exit() {
    initialize(0);
}

void Searcher::reset() {
    std::unique_lock lock_guard{mutex};
    for (auto& worker : m_workers) {
        worker->reset_thread_data();
    }
    tt.clear(m_workers.size());
}

u64 Searcher::node_count() {
    u64 nodes = 0;
    for (auto& worker : m_workers) {
        nodes += worker->search_nodes();
    }
    return nodes;
}

u64 Searcher::tb_hit_count() {
    u64 tb_hits = 0;
    tb_hits += tb_root;
    for (auto& worker : m_workers) {
        tb_hits += worker->tb_hits();
    }
    return tb_hits;
}

void Searcher::init_root_moves(const Position& root_position, RepetitionInfo& repetition_info) {
    root_moves.clear();
    root_moves.reserve(256);

    MoveGen movegen{root_position};

    MoveList noisy{};
    MoveList quiet{};

    movegen.generate_moves(noisy, quiet);

    const auto insert_root_moves = [&](const MoveList& moves) {
        for (const auto move : moves) {
            root_moves.emplace_back(move);
        }
    };

    insert_root_moves(noisy);
    insert_root_moves(quiet);

    multipv   = std::min(settings.multipv, root_moves.size());
    probe_wdl = settings.tb_enabled;

    if (!settings.tb_enabled || root_moves.empty()
        || root_position.board().get_piece_count() > tb::max_pieces()) {
        return;
    }

    const auto dtz_succeeded = tb::probe_root(root_position, repetition_info, root_moves);
    const auto root_wdl      = root_moves[0].tb_wdl;

    tb_root = root_wdl != WDL::None;

    // Avoid probing WDL when a successful DTZ probe says we're winning, to help matefinding.
    probe_wdl = !dtz_succeeded || root_wdl != WDL::Win;
}

Worker::Worker(Searcher& searcher, ThreadType thread_type) :
    m_searcher(searcher),
    m_thread_type(thread_type) {
    m_stopped = false;
    m_exiting = false;
    m_thread  = std::thread(&Worker::thread_main, this);
}

Worker::~Worker() {
    m_thread.join();
}

bool Worker::check_tm_hard_limit() {
    using namespace std::chrono_literals;

    time::TimePoint now = time::Clock::now();
    if (now - m_last_info_time >= 1s) {
        m_last_info_time = now;
        dbg_print();
    }
    if (now >= m_search_limits.hard_time_limit) {
        m_stopped = true;
        return true;
    }
    return false;
}

void Worker::exit() {
    m_exiting = true;
}

void Worker::thread_main() {
    while (true) {
        m_searcher.idle_barrier->arrive_and_wait();

        if (m_exiting) {
            return;
        }
        {
            std::shared_lock lock_guard{m_searcher.mutex};
            (void)m_searcher.started_barrier->arrive();

            start_searching();
        }
    }
}

void Worker::prepare() {
    m_stopped      = false;
    m_search_nodes = 0;
    m_tb_hits      = 0;

    m_td.root_moves.clear();
    m_td.root_moves.reserve(256);
    std::ranges::copy(m_searcher.root_moves, std::back_inserter(m_td.root_moves));
}

void Worker::start_searching() {
    m_td.psqt_states.reserve(MAX_PLY + 1);
    m_td.psqt_states.clear();
    m_td.psqt_states.emplace_back(root_position);

    // Run iterative deepening search
    if (m_thread_type == ThreadType::MAIN) {
        m_search_start = time::Clock::now();

        m_search_limits = {
          .hard_time_limit = TM::compute_hard_limit(m_search_start, m_searcher.settings,
                                                    root_position.active_color()),
          .soft_time_limit = TM::compute_soft_limit<false>(m_search_start, m_searcher.settings,
                                                           root_position.active_color(), 0.0, 0.0),
          .soft_node_limit = m_searcher.settings.soft_nodes > 0 ? m_searcher.settings.soft_nodes
                                                                : std::numeric_limits<u64>::max(),
          .hard_node_limit = m_searcher.settings.hard_nodes > 0 ? m_searcher.settings.hard_nodes
                                                                : std::numeric_limits<u64>::max(),
          .depth_limit     = m_searcher.settings.depth > 0 ? m_searcher.settings.depth : MAX_PLY};

        Move best_move = iterative_deepening<true>(root_position);

        // Print (and make sure to flush) the best move
        if (!m_searcher.settings.silent) {
            std::cout << "bestmove " << best_move << std::endl;
        }

        m_searcher.stop_searching();
    } else {
        iterative_deepening<false>(root_position);
    }
}

template<bool IS_MAIN>
Move Worker::iterative_deepening(const Position& root_position) {
    constexpr usize                             SS_PADDING = 2;
    std::array<Stack, MAX_PLY + SS_PADDING + 1> ss;

    Value base_search_score = -VALUE_INF;

    m_node_counts.fill(0);

    for (Depth search_depth = 1; search_depth < MAX_PLY; search_depth++) {
        // Call search
        m_root_depth = search_depth;

        for (auto& root_move : m_td.root_moves) {
            root_move.previous_score = root_move.score;
        }

        m_pv_start = 0;
        m_pv_end   = 0;

        for (m_pv_idx = 0; m_pv_idx < m_searcher.multipv; ++m_pv_idx) {
            if (m_pv_idx == m_pv_end) {
                // We've reached the end of this block of root moves (or this is the first PV).
                // Find the end of the next block by scanning to the next root move with a lower
                // TB rank, or the end of the list.
                // When multipv == 1, this has the effect of filtering out all suboptimal root moves
                // from being searched.

                m_pv_start = m_pv_idx;

                const auto& first_root_move = m_td.root_moves[m_pv_idx];
                for (m_pv_end = m_pv_idx + 1; m_pv_end < m_td.root_moves.size(); m_pv_end++) {
                    const auto& curr_root_move = m_td.root_moves[m_pv_end];
                    if (curr_root_move.tb_rank < first_root_move.tb_rank) {
                        break;
                    }
                }
            }

            m_seldepth = 0;

            const auto& root_move = m_td.root_moves[m_pv_idx];

            Value alpha = -VALUE_INF, beta = VALUE_INF;
            Value delta = tuned::asp_window_delta;
            if (search_depth >= 5) {
                alpha = root_move.window_score - delta;
                beta  = root_move.window_score + delta;
            }

            Value score = -VALUE_INF;

            int fail_high_reduction = 0;

            while (true) {
                int asp_window_depth = search_depth - fail_high_reduction;

                alpha = std::max(-VALUE_INF, alpha);
                beta  = std::min(VALUE_INF, beta);
                score = search<IS_MAIN, true>(root_position, &ss[SS_PADDING], alpha, beta,
                                              asp_window_depth, 0, false);

                // Sort the PVs searched so far. Effectively, find the current best PV and move it to the front.
                std::stable_sort(m_td.root_moves.begin() + static_cast<isize>(m_pv_idx),
                                 m_td.root_moves.begin() + static_cast<isize>(m_pv_end),
                                 [](const RootMove& a, const RootMove& b) {
                                     return a.score > b.score;
                                 });

                if (m_stopped) {
                    break;
                }

                if (IS_MAIN && !m_searcher.settings.silent && m_searcher.settings.multipv == 1
                    && (score <= alpha || score >= beta)) {
                    const auto now = time::Clock::now();
                    const auto elapsed_ms =
                      std::chrono::duration_cast<std::chrono::milliseconds>(now - m_search_start)
                        .count();
                    if (elapsed_ms >= 1000) {
                        print_info_line(m_pv_idx);
                    }
                }

                if (score <= alpha) {
                    beta                = (alpha + beta) / 2;
                    alpha               = score - delta;
                    fail_high_reduction = 0;
                } else if (score >= beta) {
                    beta = score + delta;
                    if (fail_high_reduction < 3) {
                        ++fail_high_reduction;
                    }
                } else {
                    break;
                }

                delta += delta;
            }

            // Sort all PVs that have been searched, either partially or fully
            std::stable_sort(m_td.root_moves.begin() + static_cast<isize>(m_pv_start),
                             m_td.root_moves.begin() + static_cast<isize>(m_pv_idx) + 1,
                             [](const RootMove& a, const RootMove& b) {
                                 return a.score > b.score;
                             });

            if (m_stopped) {
                break;
            }
        }

        // If m_stopped is true, then the search exited early.
        // It is safe to use results from this partial depth, as the previous depth's best move is always searched first.
        if (m_stopped) {
            break;
        }

        const auto& pv_move = m_td.pv_move();
        const auto  score   = pv_move.score;

        base_search_score = search_depth == 1 ? score : base_search_score;

        // Check depth limit
        if (IS_MAIN && search_depth >= m_search_limits.depth_limit) {
            break;
        }

        const auto last_best_move = pv_move.pv.first_move();

        const auto total_nodes = std::reduce(std::begin(m_node_counts), std::end(m_node_counts), 0);
        const auto best_move_nodes = m_node_counts[last_best_move.from_to()];
        const auto nodes_tm_fraction =
          static_cast<f64>(best_move_nodes) / static_cast<f64>(total_nodes);

        // Check soft node limit
        if (IS_MAIN && search_nodes() >= m_search_limits.soft_node_limit) {
            break;
        }

        time::TimePoint now = time::Clock::now();

        // Starting from depth 6, recalculate the soft time limit based on the fraction of nodes (nodes_tm_fraction)
        // We don't do it for too shallow depths because the node distribution is not stable enough
        if (IS_MAIN && search_depth >= 6) {
            f64 complexity = 0;
            if (!is_decisive_score(score)) {
                complexity = tuned::tm_complexity_mult / 1000.0 * abs(base_search_score - score)
                           * std::log(search_depth);
            }
            m_search_limits.soft_time_limit = TM::compute_soft_limit<true>(
              m_search_start, m_searcher.settings, root_position.active_color(), nodes_tm_fraction,
              complexity);
        }

        // check soft time limit
        if (IS_MAIN && now >= m_search_limits.soft_time_limit) {
            break;
        }

        if (IS_MAIN && !m_searcher.settings.silent) {
            print_info_lines();
        }
    }

    // Print last info line
    // This ensures we output our last value of search_nodes before termination, allowing for accurate search reproduction.
    if (IS_MAIN && !m_searcher.settings.silent) {
        print_info_lines();
    }

    return m_td.pv_move().pv.first_move();
}

template<bool IS_MAIN, bool PV_NODE>
Value Worker::search(
  const Position& pos, Stack* ss, Value alpha, Value beta, Depth depth, i32 ply, bool cutnode) {
    ss->pv.clear();

    if (m_stopped) {
        return 0;
    }

    alpha = std::max(alpha, mated_in(ply));
    beta  = std::min(beta, -mated_in(ply) + 1);
    if (alpha >= beta) {
        return alpha;
    }

    if (depth <= 0) {
        return quiesce<IS_MAIN, PV_NODE>(pos, ss, alpha, beta, ply);
    }

    const bool ROOT_NODE = ply == 0;
    bool       excluded  = ss->excluded_move != Move::none();

    // TODO: search nodes limit condition here
    // ...
    increment_search_nodes();
    if (PV_NODE) {
        m_seldepth = std::max(ply + 1, m_seldepth);
    }

    // Check for hard time limit
    // TODO: add control for being main search thread here
    if (IS_MAIN && (search_nodes() & 2047) == 0 && check_tm_hard_limit()) {
        return 0;
    }

    // Check for hard nodes limit
    if (IS_MAIN && search_nodes() >= m_search_limits.hard_node_limit) {
        m_stopped = true;
        return 0;
    }

    bool is_in_check = pos.is_in_check();

    // Draw checks
    if (!ROOT_NODE) {
        // Repetition check
        if (repetition_info.detect_repetition(static_cast<usize>(ply))) {
            return get_draw_score();
        }
        // 50 mr check
        if (pos.get_50mr_counter() >= 100) {
            return get_draw_score();
        }
        // Insufficient material check
        if (pos.is_insufficient_material()) {
            return get_draw_score();
        }
        // Upcoming repetition detection
        if (alpha < 0 && repetition_info.has_game_cycle(pos, static_cast<usize>(ply))) {
            if (!is_in_check) {
                auto raw_eval   = evaluate(pos);
                auto correction = m_td.history.get_correction(pos, ply, ss);
                auto eval       = adj_shuffle(pos, raw_eval) + correction;
                if (eval < 0) {
                    m_td.history.update_correction_history(pos, depth, -eval, ply, ss);
                }
            }

            alpha = 0;
            if (alpha >= beta) {
                return alpha;
            }
        }
    }

    // Return eval if we exceed the max ply.
    if (ply >= MAX_PLY) {
        return evaluate(pos);
    }

    auto tt_data = excluded ? std::nullopt : m_searcher.tt.probe(pos, ply);
    bool ttpv    = PV_NODE;

    if (!PV_NODE && tt_data) {
        if (tt_data->depth >= depth
            && (tt_data->bound() == Bound::Exact
                || (tt_data->bound() == Bound::Lower && tt_data->score >= beta)
                || (tt_data->bound() == Bound::Upper && tt_data->score <= alpha))) {
            if (depth <= 7) {
                return tt_data->score;
            }

            if (tt_data->move == Move::none()) {
                return tt_data->score;
            }

            MoveGen movegen{pos};

            if (movegen.is_legal(tt_data->move)) {
                Position pos_after     = pos.move(tt_data->move, m_td.push_psqt_state());
                auto     tt_data_after = m_searcher.tt.probe(pos_after, ply);
                m_td.pop_psqt_state();

                if (!tt_data_after) {
                    return tt_data->score;
                }

                if ((tt_data->score >= beta) == (tt_data_after->score <= -beta)) {
                    return tt_data->score;
                }
            }
        }

        // Update ttpv
        ttpv |= tt_data->ttpv();
    }

    auto syzygy_min = -VALUE_INF;
    auto syzygy_max = VALUE_INF;

    // TB Probing
    if (!ROOT_NODE && !excluded && m_searcher.settings.tb_enabled && m_searcher.probe_wdl
        && pos.board().get_piece_count() <= tb::max_pieces() && pos.get_50mr_counter() == 0
        && pos.rook_info(Color::White).is_clear() && pos.rook_info(Color::Black).is_clear()) {
        const auto wdl = tb::probe_wdl(pos);
        if (wdl != WDL::None) {
            increment_tb_hits();

            Value score;
            Bound bound;

            switch (wdl) {
            case WDL::Win:
                score = tb_win_in(ply);
                bound = Bound::Lower;
                break;
            case WDL::Draw:
                score = 0;
                bound = Bound::Exact;
                break;
            case WDL::Loss:
                score = tb_loss_in(ply);
                bound = Bound::Upper;
                break;
            default:
                unreachable();
            }

            if (bound == Bound::Exact || (bound == Bound::Upper && score <= alpha)
                || (bound == Bound::Lower && score >= beta)) {
                m_searcher.tt.store(pos, ply, -VALUE_INF, Move::none(), score, depth, ttpv, bound);
                return score;
            }

            if (PV_NODE) {
                if (bound == Bound::Upper) {
                    syzygy_max = score;
                } else {  // lower
                    if (score > alpha) {
                        alpha = score;
                    }
                    syzygy_min = score;
                }
            }
        }
    }

    // Ensure the correct move is searched first if pv_idx > 0.
    const auto tt_move = ROOT_NODE && m_root_depth > 1 ? m_td.root_moves[m_pv_idx].pv.first_move()
                       : tt_data                       ? tt_data->move
                                                       : Move::none();

    bool  improving  = false;
    Value correction = 0;
    Value raw_eval   = -VALUE_INF;
    ss->static_eval  = -VALUE_INF;
    if (!is_in_check) {
        correction = excluded ? 0 : m_td.history.get_correction(pos, ply, ss);
        raw_eval   = tt_data && !is_decisive_score(tt_data->eval) ? tt_data->eval : evaluate(pos);
        ss->static_eval = adj_shuffle(pos, raw_eval) + correction;
        improving =
          is_valid_score((ss - 2)->static_eval) && ss->static_eval > (ss - 2)->static_eval;

        if (!tt_data) {
            m_searcher.tt.store(pos, ply, raw_eval, Move::none(), -VALUE_INF, 0, ttpv, Bound::None);
        }
    }

    // Internal Iterative Reductions
    if ((PV_NODE || cutnode) && depth >= 8 && !excluded && (!tt_data || tt_move == Move::none())) {
        depth--;
    }

    // Reuse TT score as a better positional evaluation
    auto tt_adjusted_eval = ss->static_eval;
    if (tt_data && tt_data->bound() != Bound::None && !is_decisive_score(tt_data->score)
        && tt_data->bound() != (tt_data->score > ss->static_eval ? Bound::Upper : Bound::Lower)) {
        tt_adjusted_eval = tt_data->score;
    }

    if (!PV_NODE && !is_in_check && depth <= tuned::rfp_depth && !excluded
        && tt_adjusted_eval >= beta + tuned::rfp_margin * (depth - improving)) {
        return tt_adjusted_eval;
    }

    if (cutnode && !PV_NODE && !is_in_check && !pos.is_kp_endgame() && depth >= tuned::nmp_depth
        && !excluded && tt_adjusted_eval >= beta + tuned::nmp_beta_margin && !is_loss_score(beta)
        && !m_in_nmp_verification) {

        i32 R =
          tuned::nmp_base_r + depth * tuned::nmp_depth_r
          + std::min(tuned::nmp_eval_r_cap, (tt_adjusted_eval - beta) * 64 / tuned::nmp_beta_diff)
          + improving * tuned::nmp_improving_r;
        R /= 64;

        Position pos_after = pos.null_move();

        repetition_info.push(pos_after.get_hash_key(), true);

        Value null_score = -search<IS_MAIN, false>(pos_after, ss + 1, -beta, -beta + 1, depth - R,
                                                   ply + 1, !cutnode);

        repetition_info.pop();

        if (null_score >= beta) {
            if (is_decisive_score(null_score)) {
                null_score = beta;
            }

            if (depth <= tuned::nmp_verif_min_depth) {
                return null_score;
            }

            m_in_nmp_verification = true;
            Value verification =
              search<IS_MAIN, false>(pos, ss, beta - 1, beta, depth - R, ply, false);
            m_in_nmp_verification = false;

            if (verification >= beta) {
                return null_score;
            }

        } else if (null_score >= beta - 60) {
            depth--;
        }
    }

    // Razoring
    if (!PV_NODE && !excluded && !is_in_check && depth <= tuned::razor_depth
        && tt_adjusted_eval + tuned::razor_margin * depth < alpha) {
        const Value razor_score = quiesce<IS_MAIN, PV_NODE>(pos, ss, alpha, beta, ply);
        if (razor_score <= alpha) {
            return razor_score;
        }
    }

    // ProbCut (~6 elo)
    // This is a forward pruning technique. The core idea is to perform a
    // shallow search (quiescence search, followed by a limited-depth full
    // search if qsearch fails high) on promising noisy moves (captures/promotions)
    // with a significantly raised beta value (beta + margin).
    // If any such move fails high (scores >= probcut_beta), we assume the current
    // node will also fail high (score >= beta) and prune the remaining moves,
    // returning the cutoff score immediately. This saves time by not searching
    // moves in positions that are likely to be cutoffs anyway.
    if (!PV_NODE && !is_in_check && depth >= tuned::probcut_min_depth && !excluded
        && !is_decisive_score(beta)) {
        const Value probcut_beta  = beta + tuned::probcut_margin;
        const Depth probcut_depth = std::clamp<Depth>(depth - 4, 1, depth - 1);

        if (!tt_data || tt_data->depth + 3 < depth || tt_data->score >= probcut_beta) {
            MovePicker moves{pos, m_td.history, tt_move, tuned::probcut_see};

            for (Move m = moves.next(); m != Move::none(); m = moves.next()) {

                ss->cont_hist_entry = &m_td.history.get_cont_hist_entry(pos, m);
                ss->move            = m;
                ss->moved_piece     = pos.piece_at(m.from());
                ss->cont_corr_entry = &m_td.history.get_cont_corr_entry(pos, m);
                Position pos_after  = pos.move(m, m_td.push_psqt_state(), &m_searcher.tt);
                repetition_info.push(pos_after.get_hash_key(), pos.is_reversible(m));

                Value probcut_value = -quiesce<IS_MAIN, false>(pos_after, ss + 1, -probcut_beta,
                                                               -probcut_beta + 1, ply + 1);

                if (probcut_value >= probcut_beta) {
                    probcut_value =
                      -search<IS_MAIN, false>(pos_after, ss + 1, -probcut_beta, -probcut_beta + 1,
                                              probcut_depth, ply + 1, !cutnode);
                }

                repetition_info.pop();
                m_td.pop_psqt_state();
                ss->cont_hist_entry = nullptr;
                ss->move            = Move::none();
                ss->moved_piece     = PieceType::None;
                ss->cont_corr_entry = nullptr;

                if (probcut_value >= probcut_beta) {
                    m_searcher.tt.store(pos, ply, raw_eval, m, probcut_value, probcut_depth, false,
                                        Bound::Lower);
                    return probcut_value;
                }
            }
        }
    }

    MovePicker moves{pos, m_td.history, tt_move, ply, ss};
    Move       best_move    = Move::none();
    Value      best_value   = -VALUE_INF;
    i32        moves_played = 0;
    MoveList   quiets_played;
    MoveList   noisies_played;
    i32        alpha_raises      = 0;
    Value      non_pawn_material = -1;

    // Clear child's killer move.
    (ss + 1)->killer = Move::none();
    // Clear child's fail high count
    (ss + 1)->fail_high_count = 0;

    // Iterate over the move list
    for (Move m = moves.next(); m != Move::none(); m = moves.next()) {
        if (ROOT_NODE && !is_legal_root_move(m)) {
            continue;
        }

        if (m == ss->excluded_move) {
            continue;
        }

        const auto nodes_before = m_search_nodes.load(std::memory_order::relaxed);
        bool       quiet        = quiet_move(m);

        auto move_history = quiet ? m_td.history.get_quiet_stats(pos, m, ply, ss) : 0;

        if (!ROOT_NODE && !is_loss_score(best_value)) {
            // Late Move Pruning (LMP)
            const i32 lmp_limit =
              (tuned::lmp_base + tuned::lmp_lin * depth + tuned::lmp_quad * depth * depth) / 64;
            const i32 lmp_mult =
              improving ? tuned::lmp_improving_mult : tuned::lmp_not_improving_mult;
            if (moves_played >= lmp_limit * lmp_mult / 1024) {
                break;
            }

            // Forward Futility Pruning (FFP)
            Value futility = ss->static_eval + tuned::ffp_margin_base
                           + tuned::ffp_margin_mult * depth
                           + move_history * 64 / tuned::ffp_hist_div;
            if (quiet && !is_in_check && depth <= tuned::ffp_depth && futility <= alpha) {
                moves.skip_quiets();
                continue;
            }

            // Quiet History Pruning
            if (depth <= tuned::qhp_depth && !is_in_check && quiet
                && move_history < depth * tuned::qhp_threshold) {
                break;
            }

            Value see_threshold =
              quiet ? tuned::see_pvs_quiet * depth : tuned::see_pvs_noisy_quad * depth * depth / 64;
            // SEE PVS Pruning
            if (!SEE::see(pos, m, see_threshold - move_history * tuned::see_pvs_hist_mult / 1024)) {
                continue;
            }

            Value bad_noisy_futility_margin = ss->static_eval + tuned::bnfp_margin_mult * depth;
            // Bad Noisy Futility Pruning
            if (!is_in_check && depth <= tuned::bnfp_depth
                && moves.stage() == MovePicker::Stage::EmitBadNoisy
                && bad_noisy_futility_margin <= alpha) {
                if (!is_decisive_score(beta) && best_value < bad_noisy_futility_margin) {
                    best_value = bad_noisy_futility_margin;
                }
                break;
            }
        }

        // Singular extensions
        int extension = 0;
        if (!ROOT_NODE && tt_data && m == tt_move && !excluded && depth >= tuned::sing_min_depth
            && is_valid_score(tt_data->score) && !is_decisive_score(tt_data->score)
            && tt_data->depth >= depth - tuned::sing_depth_margin
            && tt_data->bound() != Bound::Upper) {
            Value singular_beta  = tt_data->score - depth * tuned::sing_beta_margin / 64;
            int   singular_depth = depth / 2;

            ss->excluded_move    = m;
            Value singular_value = search<IS_MAIN, false>(pos, ss, singular_beta - 1, singular_beta,
                                                          singular_depth, ply, cutnode);
            ss->excluded_move    = Move::none();

            if (singular_value < singular_beta) {
                extension = 1;

                // Double Extension
                Value double_margin =
                  tuned::dext_margin - (move_history / tuned::dext_hist_div * quiet);
                if (!PV_NODE && singular_value <= singular_beta - double_margin) {
                    extension = 2;
                }

                // Triple Extension
                Value triple_margin =
                  tuned::triext_margin - (move_history / tuned::triext_hist_div * quiet);
                if (!PV_NODE && quiet && singular_value <= singular_beta - triple_margin) {
                    extension = 3;
                }
            }

            // Multicut
            else if (singular_value >= beta) {
                return singular_value;
            }

            // Negative Extensions
            else if (tt_data->score >= beta) {
                extension = -1 - PV_NODE;
            }
        }

        // Simplified captures extension
        if (extension == 0 && m.is_capture() && !m.is_en_passant()) {
            PieceType captured = pos.board()[m.to()].ptype();

            if (SEE::value(captured) > SEE::value(PieceType::Pawn)) {
                if (non_pawn_material < 0) {
                    non_pawn_material =
                      static_cast<i32>(pos.ipiece_count(Color::White, PieceType::Queen)
                                       + pos.ipiece_count(Color::Black, PieceType::Queen))
                      * SEE::value(PieceType::Queen);
                    non_pawn_material +=
                      static_cast<i32>(pos.ipiece_count(Color::White, PieceType::Rook)
                                       + pos.ipiece_count(Color::Black, PieceType::Rook))
                      * SEE::value(PieceType::Rook);
                    non_pawn_material +=
                      static_cast<i32>(pos.ipiece_count(Color::White, PieceType::Bishop)
                                       + pos.ipiece_count(Color::Black, PieceType::Bishop))
                      * SEE::value(PieceType::Bishop);
                    non_pawn_material +=
                      static_cast<i32>(pos.ipiece_count(Color::White, PieceType::Knight)
                                       + pos.ipiece_count(Color::Black, PieceType::Knight))
                      * SEE::value(PieceType::Knight);
                }

                if (non_pawn_material <= tuned::capt_ext_material) {
                    extension = 1;
                }
            }
        }

        // Do move
        ss->cont_hist_entry = &m_td.history.get_cont_hist_entry(pos, m);
        ss->move            = m;
        ss->moved_piece     = pos.piece_at(m.from());
        ss->cont_corr_entry = &m_td.history.get_cont_corr_entry(pos, m);

        Position pos_after = pos.move(m, m_td.push_psqt_state(), &m_searcher.tt);
        moves_played++;

        // Put hash into repetition table. TODO: encapsulate this and any other future adjustment to do "on move" into a proper function
        repetition_info.push(pos_after.get_hash_key(), pos.is_reversible(m));

        // Get search value
        Depth new_depth = depth - 1 + extension;
        Value value;
        if (depth >= 3 && moves_played >= 2 + 2 * PV_NODE) {
            i32 reduction;

            if (quiet) {
                reduction = static_cast<i32>(tuned::lmr_quiet_base
                                             + tuned::lmr_quiet_div * log2i(depth)
                                                 * log2i(moves_played) / (1024 * 1024));
            } else {
                reduction = static_cast<i32>(tuned::lmr_noisy_base
                                             + tuned::lmr_noisy_div * log2i(depth)
                                                 * log2i(moves_played) / (1024 * 1024));
            }

            reduction -= tuned::lmr_pv_node_red * PV_NODE;

            reduction += alpha_raises * tuned::lmr_alpha_raise_red;

            reduction += (tuned::lmr_not_improving_red * !improving);

            reduction -= tuned::lmr_in_check_red * pos_after.is_in_check();

            if (cutnode) {
                reduction += tuned::lmr_cutnode_red;
                // If there is no available tt move, increase reduction
                if (!tt_data || tt_move == Move::none()) {
                    reduction += tuned::lmr_no_tt_red;
                }
            }

            if (ttpv) {
                reduction -= tuned::lmr_ttpv_red;
            }

            if (ttpv && tt_data && tt_data->score <= alpha) {
                reduction += tuned::lmr_ttpv_fail_low;
            }

            if (tt_data && tt_move.is_capture() && !m.is_capture()) {
                reduction += tuned::lmr_tt_capture_red;
            }

            if ((ss + 1)->fail_high_count > 3) {
                reduction += tuned::lmr_fail_high_red;
            }

            if (quiet) {
                reduction += (tuned::lmr_quiet_hist_base - move_history * 64 / tuned::lmr_hist_div);
                reduction +=
                  (ss->static_eval + tuned::lmr_fut_red_base + tuned::lmr_fut_red_mult * depth
                     <= alpha
                   && !is_in_check)
                  * tuned::lmr_fut_red;
            }

            if (!quiet) {
                reduction = std::min(reduction, tuned::lmr_max_red);
            }

            reduction /= 1024;

            Depth reduced_depth = std::clamp<Depth>(new_depth - reduction, 1, new_depth);
            value = -search<IS_MAIN, false>(pos_after, ss + 1, -alpha - 1, -alpha, reduced_depth,
                                            ply + 1, true);
            if (value > alpha) {
                const bool do_deeper =
                  reduced_depth < new_depth && value > best_value + tuned::lmr_deeper_margin;
                const bool do_shallower =
                  !do_deeper && new_depth > 1
                  && value < best_value + new_depth * tuned::lmr_shallower_mult / 1024;
                new_depth += do_deeper;
                new_depth -= do_shallower;

                if (reduced_depth < new_depth) {
                    value = -search<IS_MAIN, false>(pos_after, ss + 1, -alpha - 1, -alpha,
                                                    new_depth, ply + 1, !cutnode);
                    if (quiet && (value <= alpha || value >= beta)) {
                        m_td.history.update_cont_hist(pos, m, ply, ss,
                                                      value <= alpha ? -stat_malus(new_depth)
                                                                     : stat_bonus(new_depth));
                    }
                }
            }
        } else if (!PV_NODE || moves_played > 1) {
            value = -search<IS_MAIN, false>(pos_after, ss + 1, -alpha - 1, -alpha, new_depth,
                                            ply + 1, !cutnode);
        }

        if (PV_NODE && (moves_played == 1 || value > alpha)) {
            value =
              -search<IS_MAIN, true>(pos_after, ss + 1, -beta, -alpha, new_depth, ply + 1, false);
        }
        const auto nodes_after = m_search_nodes.load(std::memory_order::relaxed);
        if (ROOT_NODE) {
            m_node_counts[m.from_to()] += nodes_after - nodes_before;
        }

        // TODO: encapsulate this and any other future adjustment to do "on going back" into a proper function
        repetition_info.pop();
        m_td.pop_psqt_state();
        ss->cont_hist_entry = nullptr;
        ss->move            = Move::none();
        ss->moved_piece     = PieceType::None;
        ss->cont_corr_entry = nullptr;

        if (m_stopped) {
            return 0;
        }

        if (ROOT_NODE) {
            auto& root_move = get_root_move(m);

            root_move.window_score = value;

            if (moves_played == 1 || value > alpha) {
                root_move.searched_depth = m_root_depth;
                root_move.seldepth       = m_seldepth;

                root_move.score         = value;
                root_move.display_score = value;

                root_move.upperbound = false;
                root_move.lowerbound = false;

                if (value <= alpha) {
                    root_move.display_score = alpha;
                    root_move.upperbound    = true;
                } else if (value >= beta) {
                    root_move.display_score = beta;
                    root_move.lowerbound    = true;
                }

                root_move.pv.set(m, (ss + 1)->pv);
            } else {
                root_move.score = -VALUE_INF;
            }
        }

        if (value > best_value) {
            best_value = value;

            if (value > alpha) {
                if (PV_NODE) {
                    ss->pv.set(m, (ss + 1)->pv);
                }
                alpha     = value;
                best_move = m;
                alpha_raises++;

                if (value >= beta) {
                    ss->fail_high_count++;
                    break;
                }
            }
        }

        if (best_move != m) {
            if (quiet_move(m)) {
                quiets_played.push_back(m);
            } else {
                noisies_played.push_back(m);
            }
        }
    }

    if (best_value >= beta) {
        i32       bonus_depth = depth + (best_value >= beta + tuned::hist_bonus_depth_margin);
        const i32 bonus       = stat_bonus(bonus_depth);
        const i32 malus       = stat_malus(bonus_depth);
        if (quiet_move(best_move)) {
            ss->killer = best_move;

            m_td.history.update_quiet_stats(pos, best_move, ply, ss, bonus);
            for (Move quiet : quiets_played) {
                m_td.history.update_quiet_stats(pos, quiet, ply, ss, -malus);
            }
        } else {
            m_td.history.update_noisy_stats(pos, best_move, bonus);
        }
        for (Move noisy : noisies_played) {
            m_td.history.update_noisy_stats(pos, noisy, -malus);
        }
    }

    // Checkmate / Stalemate check
    if (best_value == -VALUE_INF) {
        if (excluded) {
            return alpha;
        } else {
            if (pos.is_in_check()) {
                return mated_in(ply);
            } else {
                return get_draw_score();
            }
        }
    }

    best_value = std::clamp(best_value, syzygy_min, syzygy_max);

    if (!excluded) {
        Bound bound = best_value >= beta        ? Bound::Lower
                    : best_move != Move::none() ? Bound::Exact
                                                : Bound::Upper;

        // Don't overwrite PV 0's tt entry (the actual best move) in a search where it was excluded.
        if (!ROOT_NODE || m_pv_idx == 0) {
            Move new_tt_move = best_move != Move::none() ? best_move
                             : tt_data                   ? tt_data->move
                                                         : Move::none();
            m_searcher.tt.store(pos, ply, raw_eval, new_tt_move, best_value, depth, ttpv, bound);
        }

        // Update to correction history.
        if (!is_in_check
            && !(best_move != Move::none() && (best_move.is_capture() || best_move.is_promotion()))
            && !((bound == Bound::Lower && best_value <= ss->static_eval)
                 || (bound == Bound::Upper && best_value >= ss->static_eval))) {
            m_td.history.update_correction_history(pos, depth, best_value - ss->static_eval, ply,
                                                   ss);
        }
    }


    return best_value;
}

template<bool IS_MAIN, bool PV_NODE>
Value Worker::quiesce(const Position& pos, Stack* ss, Value alpha, Value beta, i32 ply) {
    ss->pv.clear();

    if (m_stopped) {
        return 0;
    }

    increment_search_nodes();

    // Check for hard time limit
    if (IS_MAIN && (search_nodes() & 2047) == 0 && check_tm_hard_limit()) {
        return 0;
    }

    // Check for hard nodes limit
    if (IS_MAIN && search_nodes() >= m_search_limits.hard_node_limit) {
        m_stopped = true;
        return 0;
    }

    // 50 mr check
    if (pos.get_50mr_counter() >= 100) {
        return get_draw_score();
    }

    // Insufficient material check
    if (pos.is_insufficient_material()) {
        return get_draw_score();
    }

    // Upcoming repetition detection
    if (alpha < 0 && repetition_info.has_game_cycle(pos, static_cast<usize>(ply))) {
        alpha = 0;
        if (alpha >= beta) {
            return alpha;
        }
    }

    // Return eval if we exceed the max ply.
    if (ply >= MAX_PLY) {
        return evaluate(pos);
    }

    // TT Probing
    auto tt_data = m_searcher.tt.probe(pos, ply);
    if (!PV_NODE && tt_data
        && (tt_data->bound() == Bound::Exact
            || (tt_data->bound() == Bound::Lower && tt_data->score >= beta)
            || (tt_data->bound() == Bound::Upper && tt_data->score <= alpha))) {
        return tt_data->score;
    }

    bool  is_in_check = pos.is_in_check();
    bool  ttpv        = PV_NODE || (tt_data && tt_data->ttpv());
    Value correction  = 0;
    Value raw_eval    = -VALUE_INF;
    Value static_eval = -VALUE_INF;
    if (!is_in_check) {
        correction  = m_td.history.get_correction(pos, ply, ss);
        raw_eval    = tt_data && !is_decisive_score(tt_data->eval) ? tt_data->eval : evaluate(pos);
        static_eval = adj_shuffle(pos, raw_eval) + correction;

        if (!tt_data) {
            m_searcher.tt.store(pos, ply, raw_eval, Move::none(), -VALUE_INF, 0, ttpv, Bound::None);
        }
    }

    // Stand pat
    if (static_eval >= beta) {
        return static_eval;
    }
    alpha = std::max(alpha, static_eval);

    MovePicker moves{pos, m_td.history, Move::none(), ply, ss};
    if (!is_in_check) {
        moves.skip_quiets();
    }

    Move  best_move      = Move::none();
    Value best_value     = static_eval;
    u32   moves_searched = 0;

    // Iterate over the move list
    for (Move m = moves.next(); m != Move::none(); m = moves.next()) {
        // Bad noisies pruning
        if (!is_loss_score(best_value) && moves.stage() == MovePicker::Stage::EmitBadNoisy) {
            break;
        }

        // QS SEE Pruning
        if (!is_loss_score(best_value) && !SEE::see(pos, m, tuned::quiesce_see_threshold)) {
            continue;
        }

        // Do move
        ss->cont_hist_entry = &m_td.history.get_cont_hist_entry(pos, m);
        ss->move            = m;
        ss->moved_piece     = pos.piece_at(m.from());
        ss->cont_corr_entry = &m_td.history.get_cont_corr_entry(pos, m);
        Position pos_after  = pos.move(m, m_td.push_psqt_state(), &m_searcher.tt);
        moves_searched++;

        // If we've found a legal move, then we can begin skipping quiet moves.
        moves.skip_quiets();

        // Put hash into repetition table. TODO: encapsulate this and any other future adjustment to do "on move" into a proper function
        repetition_info.push(pos_after.get_hash_key(), pos.is_reversible(m));

        // Get search value
        Value value = -quiesce<IS_MAIN, PV_NODE>(pos_after, ss + 1, -beta, -alpha, ply + 1);

        // TODO: encapsulate this and any other future adjustment to do "on going back" into a proper function
        repetition_info.pop();
        m_td.pop_psqt_state();
        ss->cont_hist_entry = nullptr;
        ss->move            = Move::none();
        ss->moved_piece     = PieceType::None;
        ss->cont_corr_entry = nullptr;

        if (m_stopped) {
            return 0;
        }

        if (value > best_value) {
            best_value = value;

            if (value > alpha) {
                alpha     = value;
                best_move = m;

                if (value >= beta) {
                    break;
                }
            }
        }
    }

    // Checkmate check
    if (is_in_check && moves_searched == 0) {
        return -VALUE_WIN + 1;
    }

    // Store to the TT
    Bound bound   = best_value >= beta ? Bound::Lower : Bound::Upper;
    Move  tt_move = best_move != Move::none() ? best_move : tt_data ? tt_data->move : Move::none();
    m_searcher.tt.store(pos, ply, raw_eval, tt_move, best_value, 0, ttpv, bound);

    return best_value;
}

Value Worker::evaluate(const Position& pos) {
#ifndef EVAL_TUNING
    return std::clamp<Value>(
      static_cast<Value>(Clockwork::evaluate_stm_pov(pos, m_td.psqt_states.back())), -VALUE_WIN + 1,
      VALUE_WIN - 1);
#else
    return -VALUE_INF;  // Not implemented in tune mode
#endif
}

Value Worker::adj_shuffle(const Position& pos, Value value) {
    // During datagen, use raw evals only.
    // source: chef.
    if (m_searcher.settings.datagen) {
        return value;
    }
    // Material scaling
    const i32 np_mat = tuned::knight_scale_val
                       * (pos.i32piece_count(Color::White, PieceType::Knight)
                          + pos.i32piece_count(Color::Black, PieceType::Knight))
                     + tuned::bishop_scale_val
                         * (pos.i32piece_count(Color::White, PieceType::Bishop)
                            + pos.i32piece_count(Color::Black, PieceType::Bishop))
                     + tuned::rook_scale_val
                         * (pos.i32piece_count(Color::White, PieceType::Rook)
                            + pos.i32piece_count(Color::Black, PieceType::Rook))
                     + tuned::queen_scale_val
                         * (pos.i32piece_count(Color::White, PieceType::Queen)
                            + pos.i32piece_count(Color::Black, PieceType::Queen));
    value = (value * (tuned::mat_scale_base + np_mat)) / 32768;
    // Scale down the value when the fifty-move counter is high.
    i32 clock = pos.get_50mr_counter();
    value     = value * (tuned::adj_shuffle_div - clock) / tuned::adj_shuffle_div;

    return value;
}

void Worker::print_info_line(usize pv_idx) {
    const auto& root_move = m_td.root_moves[pv_idx];

    auto score = root_move.display_score;

    auto upperbound = root_move.upperbound;
    auto lowerbound = root_move.lowerbound;

    if (root_move.score == -VALUE_INF) {
        score = root_move.previous_score;

        upperbound = false;
        lowerbound = false;
    }

    if (score < root_move.tb_min_score || score > root_move.tb_max_score) {
        score = std::clamp(score, root_move.tb_min_score, root_move.tb_max_score);

        // root TB scores are exact
        upperbound = false;
        lowerbound = false;
    }

    // Lambda to convert internal units score to uci score. TODO: add eval rescaling here once we get one
    auto format_score = [](Value score) {
        static constexpr Value TB_DISPLAY_BASE = 30000;
        if (is_mating_score(score)) {
            return "mate " + std::to_string((VALUE_MATED + 1 - score) / 2);
        }
        if (is_being_mated_score(score)) {
            return "mate " + std::to_string(-(VALUE_MATED + score + 1) / 2);
        }
        if (is_tb_win_score(score)) {
            return "cp " + std::to_string(TB_DISPLAY_BASE + score - VALUE_TB_WIN);
        }
        if (is_tb_loss_score(score)) {
            return "cp " + std::to_string(-TB_DISPLAY_BASE + score + VALUE_TB_WIN);
        }
        return "cp " + std::to_string(score / 4);
    };

    // Get current time
    auto curr_time = time::Clock::now();

    std::cout << std::dec << "info";

    if (m_searcher.settings.multipv > 1) {
        std::cout << " multipv " << (pv_idx + 1);
    }

    std::cout << " depth " << root_move.searched_depth << " seldepth " << root_move.seldepth
              << " score " << format_score(score);
    if (upperbound) {
        std::cout << " upperbound";
    }
    if (lowerbound) {
        std::cout << " lowerbound";
    }
    std::cout << " nodes " << m_searcher.node_count() << " nps "
              << time::nps(m_searcher.node_count(), curr_time - m_search_start);
    if (root_move.searched_depth >= 16) {
        std::cout << " hashfull " << m_searcher.tt.hashfull();
    }
    std::cout << " time " << time::cast<time::Milliseconds>(curr_time - m_search_start).count();
    if (m_searcher.settings.tb_enabled) {
        std::cout << " tbhits " << m_searcher.tb_hit_count();
    }
    std::cout << " pv " << root_move.pv << std::endl;
}

void Worker::print_info_lines() {
    for (usize pv_idx = 0; pv_idx < m_searcher.multipv; ++pv_idx) {
        print_info_line(pv_idx);
    }
}
}  // namespace Search
}  // namespace Clockwork
