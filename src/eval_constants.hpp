#pragma once

#include "eval_types.hpp"

namespace Clockwork {

// clang-format off
inline const PParam PAWN_MAT   = S(138, 263);
inline const PParam KNIGHT_MAT = S(386, 1320);
inline const PParam BISHOP_MAT = S(249, 1239);
inline const PParam ROOK_MAT   = S(360, 1183);
inline const PParam QUEEN_MAT  = S(463, 2476);

inline const PParam TEMPO_VAL  = S(75, 59);

inline const PParam BISHOP_XRAY_PAWNS   = S(-14, -7);
inline const PParam BISHOP_PAIR_VAL   = S(79, 396);
inline const PParam ROOK_OPEN_VAL     = S(115, 1);
inline const PParam ROOK_SEMIOPEN_VAL = S(49, 19);
inline const PParam MINOR_BEHIND_PAWN = S(14, 44);
inline const PParam RESTRICTED_SQUARES = S(21, 4);
inline const PParam SPACE_VAL = S(71, -51);

inline const PParam DOUBLED_PAWN_VAL = S(-17, -101);
inline const PParam ISOLATED_PAWN_VAL = S(-14, -44);

inline const PParam POTENTIAL_CHECKER_VAL = S(-45, -50);
inline const PParam OUTPOST_KNIGHT_VAL    = S(53, 34);
inline const PParam OUTPOST_BISHOP_VAL    = S(43, 39);

inline const PParam PAWN_PUSH_THREAT_KNIGHT = S(38, 62);
inline const PParam PAWN_PUSH_THREAT_BISHOP = S(42, 1);
inline const PParam PAWN_PUSH_THREAT_ROOK   = S(22, 60);
inline const PParam PAWN_PUSH_THREAT_QUEEN  = S(57, -36);

inline const std::array<PParam, 6> PAWN_PHALANX = {
    S(19, -17), S(42, 23), S(55, 82), S(122, 240), S(420, 432), S(757, 845),
};
inline const std::array<PParam, 5> DEFENDED_PAWN = {
    S(55, 24), S(43, 25), S(47, 75), S(97, 187), S(393, 127),
};
inline const std::array<PParam, 6> PASSED_PAWN = {
    S(-71, -169), S(-68, -129), S(-37, -10), S(9, 104), S(97, 332), S(247, 518),
};
inline const std::array<PParam, 6> PASSED_CLEAR_STOPPERS = {
    S(-48, 68), S(-76, 59), S(-48, 105), S(-92, 208), S(-85, 284), S(-11, 175),
};
inline const std::array<PParam, 6> PASSED_CLEAR_FORWARD = {
    S(7, 52), S(-4, 46), S(-53, 96), S(-11, 99), S(82, 90), S(41, 171),
};
inline const std::array<PParam, 6> DEFENDED_PASSED_PUSH = {
    S(21, -31), S(18, 4), S(12, 35), S(30, 77), S(90, 210), S(352, 123),
};
inline const std::array<PParam, 6> BLOCKED_PASSED_PAWN = {
    S(3, -21), S(-2, 9), S(-11, -21), S(-4, -73), S(-22, -161), S(-186, -403),
};

inline const std::array<PParam, 8> FRIENDLY_KING_PASSED_PAWN_DISTANCE = {
    S(0, 0), S(11, 180), S(1, 137), S(-3, 66), S(7, 31), S(26, 32), S(60, 28), S(74, 1),
};
inline const std::array<PParam, 8> ENEMY_KING_PASSED_PAWN_DISTANCE = {
    S(0, 0), S(-143, -17), S(-9, 0), S(-11, 86), S(27, 115), S(44, 147), S(52, 159), S(47, 141),
};

inline const std::array<PParam, 9> KNIGHT_MOBILITY = {
    S(-30, -94), S(51, 227), S(84, 386), S(107, 461), S(131, 518), S(147, 570), S(167, 587), S(187, 600), S(208, 570),
};
inline const std::array<PParam, 14> BISHOP_MOBILITY = {
    S(-3, -4), S(63, 290), S(120, 410), S(140, 497), S(158, 559), S(169, 602), S(174, 631), S(175, 658), S(178, 670), S(185, 679), S(198, 667), S(213, 656), S(216, 661), S(208, 628),
};
inline const std::array<PParam, 15> ROOK_MOBILITY = {
    S(303, 371), S(218, 596), S(241, 645), S(258, 676), S(269, 702), S(273, 720), S(277, 740), S(282, 748), S(286, 761), S(291, 770), S(293, 778), S(290, 787), S(294, 788), S(302, 773), S(322, 733),
};
inline const std::array<PParam, 28> QUEEN_MOBILITY = {
    S(347, 496), S(478, 750), S(504, 934), S(524, 1106), S(545, 1155), S(554, 1213), S(559, 1268), S(561, 1302), S(566, 1330), S(570, 1348), S(572, 1367), S(577, 1376), S(578, 1388), S(582, 1390), S(578, 1404), S(579, 1406), S(573, 1414), S(570, 1414), S(572, 1410), S(578, 1403), S(566, 1402), S(583, 1381), S(550, 1405), S(512, 1404), S(470, 1411), S(435, 1436), S(369, 1480), S(391, 1421),
};

inline const PParam PAWN_THREAT_KNIGHT = S(210, 201);
inline const PParam PAWN_THREAT_BISHOP = S(171, 278);
inline const PParam PAWN_THREAT_ROOK   = S(197, 159);
inline const PParam PAWN_THREAT_QUEEN  = S(165, 21);

inline const std::array<std::array<PParam, 5>, 2> MINOR_THREAT = {{
  {{ S(9, 64), S(100, 124), S(108, 141), S(189, 86), S(178, 12), }},
  {{ S(5, 71), S(90, 119), S(105, 142), S(216, 642), S(171, -54), }},
}};
inline const std::array<std::array<PParam, 5>, 2> ROOK_THREAT = {{
  {{ S(9, 78), S(48, 119), S(64, 130), S(20, 11), S(174, -120), }},
  {{ S(-3, 69), S(61, 88), S(96, 92), S(11, 21), S(176, 1232), }},
}};
inline const PParam KING_THREAT  = S(26, 118);
inline const PParam HANGING_PAWN  = S(36, 88);
inline const PParam HANGING_NON_PAWN  = S(70, 31);

inline const std::array<PParam, 2> KNIGHT_ON_QUEEN = {
    S(23, -12), S(9, 56),
};
inline const std::array<PParam, 2> BISHOP_ON_QUEEN = {
    S(50, 37), S(71, -27),
};
inline const std::array<PParam, 2> ROOK_ON_QUEEN = {
    S(42, -7), S(34, -33),
};

inline const std::array<PParam, 9> BISHOP_PAWNS = {
    S(8, -21), S(6, -21), S(1, -33), S(-6, -44), S(-15, -55), S(-22, -63), S(-26, -77), S(-33, -72), S(-33, -136),
};

inline const PParam ROOK_LINEUP = S(20, 87);

inline const std::array<std::array<PParam, 6>, 6> IMBALANCE = {{
  {{ S(0, 0), S(-40, 159), S(-181, 40), S(746, -926), S(259, -197), S(-105, -246), }},
  {{ S(-236, -20), S(166, 425), S(66, 106), S(153, 45), S(-77, -187), S(-495, -1132), }},
  {{ S(-1127, 229), S(461, 1818), S(569, 590), S(864, 825), S(1050, 640), S(109, -86), }},
  {{ S(0, 0), S(474, 1700), S(748, 627), S(0, 0), S(1188, 989), S(426, -16), }},
  {{ S(-1156, -651), S(383, 2360), S(321, 935), S(482, 1072), S(615, -794), S(586, -4455), }},
  {{ S(-2718, 147), S(670, 5625), S(1282, 3593), S(2043, 3453), S(-342, 2034), S(0, 0), }},
}};

inline const std::array<PParam, 48> PAWN_PSQT = {
    S(310, 409),    S(175, 545),    S(193, 520),    S(245, 494),    S(245, 432),    S(219, 460),    S(220, 459),    S(327, 370),    //
    S(143, 258),    S(140, 315),    S(109, 297),    S(118, 229),    S(111, 188),    S(87, 209),     S(98, 244),     S(76, 264),     //
    S(127, 213),    S(95, 249),     S(105, 236),    S(93, 165),     S(79, 147),     S(68, 171),     S(42, 186),     S(47, 218),     //
    S(80, 145),     S(51, 191),     S(79, 175),     S(75, 117),     S(54, 104),     S(47, 145),     S(3, 159),      S(5, 158),      //
    S(66, 102),     S(102, 112),    S(86, 197),     S(79, 161),     S(55, 150),     S(33, 155),     S(-1, 150),     S(-8, 140),     //
    S(90, 126),     S(176, 100),    S(175, 123),    S(131, 181),    S(102, 155),    S(76, 151),     S(35, 160),     S(18, 155),     //
};
inline const std::array<PParam, 64> KNIGHT_PSQT = {
    S(-243, -282),  S(-198, 360),   S(-229, 424),   S(87, 340),     S(1, 330),      S(-240, 401),   S(-280, 388),   S(-331, -188),  //
    S(49, 290),     S(48, 300),     S(144, 272),    S(151, 343),    S(162, 317),    S(113, 276),    S(42, 280),     S(3, 282),      //
    S(86, 262),     S(92, 302),     S(91, 327),     S(122, 347),    S(109, 336),    S(65, 311),     S(52, 293),     S(10, 276),     //
    S(140, 315),    S(139, 326),    S(141, 347),    S(153, 387),    S(159, 368),    S(122, 324),    S(105, 281),    S(81, 295),     //
    S(131, 294),    S(151, 268),    S(156, 303),    S(144, 351),    S(139, 331),    S(122, 308),    S(112, 265),    S(82, 258),     //
    S(73, 189),     S(99, 200),     S(106, 243),    S(116, 298),    S(114, 285),    S(87, 230),     S(71, 205),     S(29, 166),     //
    S(97, 223),     S(88, 261),     S(83, 206),     S(94, 235),     S(89, 229),     S(62, 170),     S(16, 253),     S(-2, 158),     //
    S(7, 154),      S(67, 181),     S(84, 203),     S(98, 214),     S(83, 216),     S(40, 175),     S(28, 188),     S(-28, 76),     //
};
inline const std::array<PParam, 64> BISHOP_PSQT = {
    S(2, 423),      S(-94, 530),    S(-276, 610),   S(-141, 522),   S(-149, 540),   S(-135, 550),   S(-68, 522),    S(-25, 519),    //
    S(81, 377),     S(41, 505),     S(62, 483),     S(59, 485),     S(60, 491),     S(82, 439),     S(95, 435),     S(61, 410),     //
    S(163, 416),    S(138, 447),    S(144, 473),    S(141, 468),    S(143, 446),    S(134, 451),    S(114, 447),    S(140, 379),    //
    S(126, 393),    S(165, 433),    S(181, 436),    S(199, 475),    S(212, 464),    S(160, 420),    S(156, 400),    S(119, 380),    //
    S(153, 364),    S(151, 407),    S(191, 416),    S(206, 440),    S(199, 431),    S(184, 426),    S(140, 395),    S(122, 360),    //
    S(170, 380),    S(193, 376),    S(211, 400),    S(184, 434),    S(180, 415),    S(177, 414),    S(175, 399),    S(142, 360),    //
    S(145, 333),    S(237, 313),    S(180, 375),    S(165, 387),    S(153, 379),    S(165, 343),    S(170, 323),    S(154, 356),    //
    S(158, 331),    S(144, 370),    S(146, 377),    S(156, 369),    S(142, 361),    S(156, 391),    S(162, 370),    S(156, 335),    //
};
inline const std::array<PParam, 64> ROOK_PSQT = {
    S(331, 619),    S(353, 639),    S(301, 682),    S(292, 653),    S(354, 624),    S(306, 644),    S(326, 656),    S(322, 636),    //
    S(267, 639),    S(312, 648),    S(356, 617),    S(310, 617),    S(357, 608),    S(322, 627),    S(274, 653),    S(269, 646),    //
    S(249, 613),    S(361, 557),    S(393, 548),    S(362, 532),    S(364, 566),    S(303, 598),    S(290, 612),    S(248, 647),    //
    S(215, 584),    S(278, 592),    S(284, 588),    S(269, 586),    S(300, 565),    S(271, 592),    S(256, 606),    S(213, 622),    //
    S(184, 528),    S(237, 546),    S(225, 581),    S(190, 592),    S(207, 589),    S(205, 602),    S(191, 596),    S(166, 602),    //
    S(189, 442),    S(268, 453),    S(246, 495),    S(219, 519),    S(234, 520),    S(221, 533),    S(218, 512),    S(174, 526),    //
    S(119, 420),    S(247, 369),    S(241, 430),    S(227, 478),    S(237, 475),    S(223, 485),    S(218, 462),    S(185, 457),    //
    S(180, 381),    S(200, 431),    S(262, 428),    S(271, 427),    S(276, 440),    S(253, 459),    S(251, 443),    S(231, 437),    //
};
inline const std::array<PParam, 64> QUEEN_PSQT = {
    S(449, 880),    S(523, 841),    S(405, 998),    S(354, 1061),   S(386, 1044),   S(441, 942),    S(429, 882),    S(376, 926),    //
    S(410, 903),    S(423, 937),    S(386, 1001),   S(283, 1089),   S(329, 1075),   S(398, 920),    S(417, 878),    S(398, 857),    //
    S(379, 912),    S(414, 937),    S(378, 996),    S(364, 996),    S(384, 1011),   S(420, 922),    S(449, 834),    S(427, 821),    //
    S(374, 854),    S(381, 914),    S(346, 957),    S(358, 989),    S(387, 979),    S(382, 907),    S(426, 831),    S(400, 819),    //
    S(364, 822),    S(367, 811),    S(365, 852),    S(349, 911),    S(355, 952),    S(384, 894),    S(384, 844),    S(397, 775),    //
    S(364, 709),    S(400, 671),    S(401, 743),    S(374, 784),    S(389, 800),    S(392, 839),    S(408, 786),    S(389, 769),    //
    S(332, 540),    S(372, 494),    S(378, 572),    S(406, 629),    S(405, 677),    S(408, 659),    S(388, 688),    S(401, 674),    //
    S(314, 514),    S(355, 352),    S(377, 379),    S(387, 487),    S(405, 553),    S(405, 543),    S(402, 562),    S(371, 626),    //
};
inline const std::array<PParam, 64> KING_PSQT = {
    S(272, -466),   S(361, 58),     S(247, 255),    S(-43, 412),    S(0, 0),        S(0, 0),        S(0, 0),        S(0, 0),        //
    S(333, -177),   S(270, 162),    S(132, 324),    S(-32, 391),    S(0, 0),        S(0, 0),        S(0, 0),        S(0, 0),        //
    S(183, 6),      S(187, 146),    S(51, 309),     S(-130, 418),   S(0, 0),        S(0, 0),        S(0, 0),        S(0, 0),        //
    S(48, -18),     S(121, 82),     S(-69, 300),    S(-213, 437),   S(0, 0),        S(0, 0),        S(0, 0),        S(0, 0),        //
    S(-74, -54),    S(8, 28),       S(-67, 214),    S(-221, 359),   S(0, 0),        S(0, 0),        S(0, 0),        S(0, 0),        //
    S(-32, -96),    S(35, -27),     S(-54, 170),    S(-139, 287),   S(0, 0),        S(0, 0),        S(0, 0),        S(0, 0),        //
    S(48, -190),    S(51, -101),    S(-24, 54),     S(-117, 180),   S(0, 0),        S(0, 0),        S(0, 0),        S(0, 0),        //
    S(-12, -285),   S(22, -177),    S(-72, -31),    S(-89, -1),     S(0, 0),        S(0, 0),        S(0, 0),        S(0, 0),        //
};

inline const PParam KS_NO_QUEEN = S(-68, -69);

inline const std::array<PParam, 5> PT_INNER_RING_ATTACKS = {
    S(7, -1), S(11, 1), S(10, 1), S(5, -1), S(2, -4),
};
inline const std::array<PParam, 5> PT_OUTER_RING_ATTACKS = {
    S(4, -2), S(7, -1), S(3, -0), S(3, -0), S(3, 0),
};

inline const PParam KS_FLANK_ATTACK = S(4, -3);
inline const PParam KS_FLANK_DEFENSE = S(-3, -1);
inline const PParam KS_FLANK_DOUBLE_ATTACK   = S(3, -1);
inline const PParam KS_FLANK_DOUBLE_DEFENSE  = S(-2, 0);

inline const std::array<std::array<PParam, 7>, 4> KING_SHELTER = {{
  {{ S(13, 1), S(-7, 12), S(-3, 1), S(6, -2), S(13, -9), S(5, -9), S(8, -21), }},
  {{ S(2, 13), S(-18, 7), S(-13, 12), S(-4, 12), S(-0, 9), S(-5, 6), S(-10, -0), }},
  {{ S(-2, 16), S(-9, 5), S(-7, 19), S(-1, 16), S(-1, 15), S(-4, 13), S(-10, -4), }},
  {{ S(2, 24), S(-7, 15), S(-0, 20), S(5, 18), S(5, 15), S(6, 20), S(8, 17), }},
}};
inline const std::array<PParam, 7> BLOCKED_SHELTER_STORM = {
    S(0, 0), S(0, 0), S(-5, 24), S(-18, 7), S(-19, 12), S(-16, 17), S(-4, 12),
};
inline const std::array<std::array<PParam, 7>, 4> SHELTER_STORM = {{
  {{ S(-6, 8), S(-44, -290), S(-12, -49), S(-7, -4), S(-11, 2), S(-14, 8), S(-14, 7), }},
  {{ S(-2, 1), S(-26, -228), S(-7, -50), S(-8, -11), S(-10, -3), S(-17, 4), S(-8, 3), }},
  {{ S(-10, 6), S(-3, -129), S(6, -30), S(-4, -6), S(-11, 3), S(-17, 8), S(-14, 9), }},
  {{ S(-9, 2), S(3, -61), S(5, -24), S(-6, 2), S(-15, 7), S(-20, 4), S(-17, 5), }},
}};
inline TunableSigmoid<32> KING_SAFETY_ACTIVATION(
        1536, 1538, -19, -3
);

inline VParam WINNABLE_PAWNS = V(-40);
inline VParam WINNABLE_SYM = V(96);
inline VParam WINNABLE_ASYM = V(90);
inline VParam WINNABLE_PAWN_ENDGAME = V(36);
inline VParam WINNABLE_BIAS = V(-208);

// Epoch duration: 4.52778s
// clang-format on
}  // namespace Clockwork
