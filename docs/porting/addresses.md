# Lang's addresses

The engine in `psion_engine/` is Richard Lang's 8086 code rewritten in C. This
note says where each part comes from: for its functions, the address in
Psion's code segment (`0259`, `Chess2.ovl`), and for its variables and
tables, the address in the data segment. It is for comparing the C with
the original, or with psion-uci's notes; to use or read the engine it is
not needed. The comments no longer give the addresses (they were moved
here on 2026-12-21); the code still has some as values, where Lang's
code uses them as data: the threats' base `5A92h` (`search.c`), the
addresses the attack test walks (`attacks.c`), and the handler numbers
in `names.h`.

The last revision with the addresses in the code, in the comments next
to each step, is `f23acaf`.

> **Frozen** at the tag `port-tools` (2026-12-23): the names are those of
> that revision, and nothing checks them any more (`tools/check_addresses.py`
> is at the tag too). Functions renamed or merged since keep the
> addresses given here.

An address is hexadecimal. "Places inside" are the addresses within a
function where the code of that step starts. See
[code-map.md](code-map.md) for the layout of `Chess2.ovl`,
[stack.md](stack.md) for how Lang's code uses the stack, and
[data.md](data.md) for the analysis of the data.

## The functions

### `search.c`

Lang's code: 0D8C..0E83, 0FFD..1165, 1244..15CD, 1731..17BB.

| Function | Address | Places inside |
|---|---|---|
| `subsearch` | 0D92 | 0DAA the next move, made; 0DA7 illegal; 0DA2 done with it; 0D99 the caller's cutoff; 0DE7 the worse ones down; 0E07 the end of the move list; 0E80 none went deeper; 0E17 the sorted list's moves in place of their scores and entries, each marked 1 in the move list; 0E25 the move list's top ten places freed; 0E4B; 0E64 the end of the list |
| `root_scores` | 0D8C |  |
| `judge_by_bound` | 1799 (175A, 1778, 1796) | 1754; 173B no reply |
| `ply_budget` | 175D, 177B |  |
| `evaluate_move` | 2974 |  |
| `root_time_up` | 127F..12C5 |  |
| `matters_under_threat` | 155F..15CA |  |
| `new_best_root` | 14BA |  |
| `move_scored` | 14A4 |  |
| `scored_without_line` | 1444 |  |
| `scored_as_draw` | 143B |  |
| `repetition` | 1247 |  |
| `ply_below_searched` | 142A, 14A2 |  |
| `search_deeper` | 12E3 | 12CC a mate in fewer plies found already; 12F4 what the way back needs; 131C the new ply |
| `search_move` | 1276 | 12D9 the bound two plies up (704A + ply) as the next ply's |
| `move_decided` | 1520 | 14CA |
| `skips_move_back` | 1255, 1530 |  |
| `judge_move` | 1511 | 1530 a move back |
| `search_list` | 1267, 14FE |  |
| `next_first` | 139C, 1416 |  |
| `make_first` | 1350, 136C, 13AC |  |
| `search_first` |  | 138C illegal; 13E6 |
| `generate_moves` | 13EB | 0632 MOVE-NOW; 14CA |
| `iteration_search` | 1267 | 145C |
| `iterate` | 1089 | 1147 a root move failed high; 1125 at the lower bound (failing low) |
| `random_move` | 10EF | 1141; 1134 the move chosen goes first |
| `choose_move` | 1041..10C7 | 4249; 1141 |
| `search_driver` | 0FFD | 0D8C 0D92 for the root; 1041 the root's score as the iteration's start; 10C7 the search's time into the clock account (7268) |

| Address | What it does |
|---|---|
| 0FFD | the driver: the root moves (or a book move), then the iterations (the time, the step, the per-ply table, the window, 1267) until the step, the clock or the score says stop |
| 1267 | an iteration's search, a depth-first search, a function call a ply (search_ply()): each move made and given to the ply's routine (psion_engine/plies.c, and 175A/1778/1796 here), which decides: done, deeper, or a cutoff; back from a ply its score is compared with the bounds of the ply above |
| 0D92 | the sub-search, at the plies of the step (5A66): each move of the ply made and given to the ply's routine; those sent deeper sorted by their score (03E0), the best ten put first in the move list, the others closed up below; a cutoff is the ply's |

### `plies.c`

Lang's code: 1633..1639, 17F3..195A.

| Function | Address | Places inside |
|---|---|---|
| `within_bound` | 1926, 194E |  |
| `margin_96` | 1937 |  |
| `margin_44` | 191C |  |
| `margin_23` | 18FF |  |
| `by_threats` | 18C8 |  |
| `margin_8` | 18DD |  |
| `margin_5` | 1898 |  |
| `after_move` | 17F6 |  |
| `quiescence_checks` | 1870 |  |
| `quiescence` | 1824 | 184D a score beyond the bound below |

| Address | What it does |
|---|---|
| 1633 | evaluate, then deeper |
| 1821 | the quiescence of captures: stop at a score beyond the bound, else by the checks and the threats |
| 186D | the same, with the extensions of 1895 |
| 1895 | a margin of 5 (3 without threats) against the bound, then of 60 for a check, and of 10 less the score before the threats |
| 18DA | a margin of 8 against the bound and 20 more, by the threats |
| 18FC | a margin of 23 (or 64) against the ply's own bound |
| 1919 | a margin of 44 against it, or the score before the threats more |
| 1934 | a margin of 96, likewise |

### `ply.c`

Lang's code: 17BC..17F2, 195B..1B1C.

| Function | Address | Places inside |
|---|---|---|
| `new_bound` | 17BC |  |
| `ply_schedule` | 195B | 1992 |
| `arrive` | 1B07, 1B16 |  |
| `by_table` | 1A72 | 1ACD a slider; 1AE6 a knight; 1AF5 the king; 1A89 a pawn; 1AA3 a capture, or en passant to an empty square |
| `castling` | 19AE | 19FC the rook, unmoved |
| `special` | 1A0F |  |
| `move_possible` | 1A51 |  |

| Address | What it does |
|---|---|
| 17BC | a score better than the ply's bound: the new bound, the move as the ply's killer and as its line (see psion_engine/lines.c); a C function of the search's (psion_engine/search.c, 1799) |
| 195B | the schedule of the plies for the next iteration: the words at 5A94 (the routine of each ply, see docs/porting/stack.md), from the iteration's step (5A67) and the table at 0416 (plain C: only the driver calls it) |
| 1A51 | move_possible(): whether the move (from-square high, to-square low: the squares' bytes, with the bits 11h for the special moves) can be played in the position. For the killers and the move back (psion_engine/makemove.c). |

### `lines.c`

Lang's code: 15CE..1632.

| Function | Address | Places inside |
|---|---|---|
| `deep` | 1623 |  |
| `store_line` | 15CE |  |
| `store_move` | 15FF |  |

| Address | What it does |
|---|---|
| 15CE | the move at `entry` as the ply's killer, and as the first move of its line, followed by the next ply's line (but at the ply 10h) |
| 15FF | the same, with the move alone as the line |
| 163A | 1B1D (does the move give check), then the ply's bound: a per-ply routine of the even steps, which the UCI program's levels do not use (not here) |

### `rootlist.c`

Lang's code: 1166..1243.

| Function | Address | Places inside |
|---|---|---|
| `keep_line_at` | 1166 |  |
| `copy_line` | 1192 |  |
| `best_first` | 11A6 | 11F8 find the end of the list, then move the entries one place on from the end, backwards |
| `keep_lines` | 1213 |  |

| Address | What it does |
|---|---|
| 1166 | keep the current line (70B4..) in the table at 6E02, at the place of the root move `entry` |
| 1192 | copy a line (up to 5 moves, ending in 0) into the killers of plies 2 to 6 (7002..) |
| 11A6 | put the root move `entry` first in the root list, with its line; in the iterations whose counter (5A67) has its low two bits clear, rotate the list instead (then it returns 1: ZF) |
| 1213 | 1166 and 1192 (from where 1166 ended), then a correction of the balance at 5A42 |

### `schedule.c`

Lang's code: 0E84..0FFC.

| Function | Address | Places inside |
|---|---|---|
| `time_used` | 0E84 |  |
| `psion_time_for_move` | 0EB1 |  |
| `psion_next_iteration` | 0F46 |  |
| `psion_iteration_window` | 0FD8 |  |

| Address | What it does |
|---|---|
| 0E84 | the time used so far by the level's schedule: 7268 = the level's time per move (the table at 0417, by the level at 725A; 7263) times the moves played less two |
| 0EB1 | the time for this move: the moves to the next time control (by tens), the time left for them, and from it the normal time (5A78) and the most (5A7A); three quarters of the normal time for the last move before the control and for a recapture. With a level of its own (725A negative) none. |
| 0F46 | the step of the next iteration (5A67, from the table at 0408 into 714C) from the time used so far (5A7C, 713C) against the time for the move; 0 to stop |
| 0FD8 | the window of the next iteration (704C, 704E, 713A): around the last score, or open |

### `repeat.c`

Lang's code: 4186..423E (4373 is in book.c).

| Function | Address | Places inside |
|---|---|---|
| `repeats_from` | 41BC |  |
| `psion_repeats` | 41B5 |  |
| `psion_random_next` | 4186 |  |
| `repeated_twice` | 41A1 |  |

| Address | What it does |
|---|---|
| 4186 | the next random number: 714E += rol(X,5) - (ror(X+5,7) ^ X), X = 714E (psion_random_next()) |
| 41BC | whether the position repeats: back from a place in the list of moves made (a word each: from and to), up to the last irreversible move (any of the bits 1111h), while at most four pieces have moved and all have come back to where they started (repeats_from()); a repetition counts with the same side to move (the parity of the distance, kept at 5A4C) |
| 41B5 | 41BC from the current ply (7264 + 7076): psion_repeats(), for the search |
| 41A1 | a second repetition (41BC twice), unless 5A73 is 100 or more: repeated_twice(), for the game loop |

### `evaluate.c`

Lang's code: 2974..2992.

| Function | Address | Places inside |
|---|---|---|
| `evaluation` | 2974 |  |

| Address | What it does |
|---|---|
| 2989 | nothing (a knight, a pawn, or a captured piece's slot) |
| 298C | the white king: on with black's list |
| 2E2E, 2E36, 2E3B, 2F6F, 2F77, 2F7C | the sliders (psion_engine/sliders.c) |
| 2A3B | the black king: the end (psion_engine/evalend.c) |

### `sliders.c`

Lang's code: 2E2E..2F6E (white), 2F6F..30AF (black).

| Function | Address | Places inside |
|---|---|---|
| `xray` | 2E61 |  |
| `half_line` | 2E2E..2F6E | 2EA2 x-ray through it; 2E80 what is behind it |
| `scan_slider` | 2E2E, 2E36, 2E3B, 2F6F, 2F77, 2F7C |  |

### `evalend.c`

Lang's code: 2993..2E2D.

| Function | Address | Places inside |
|---|---|---|
| `unpin_slider` | 2993 |  |
| `unpin_knight` | 29C4 |  |
| `unpin_pawn` | 29DF |  |
| `work_list` | 2A27..2A39, 2A11 |  |
| `king_safety` | 2A3B..2A85, 2CDE..2D11 |  |
| `seventh_rank` | 2D13..2D94 (white) and 2D96..2E18 (black) |  |
| `pawn_structure` | 2A8A..2B0A | 2AB3 the files' masks through the table at 6D00; 2AE7 no pawn can promote soon; 2AFA |
| `exchange` | 2B8E..2BE2 |  |
| `record_threat` | 2BE4..2C48 |  |
| `exchanges` | 2B29..2B4A (white) and 2B6D..2B8C (black) |  |
| `score` | 2C4A..2CDD |  |
| `eval_finish` | 2A3B | 2B50 the other side |

### `setup.c`

Lang's code: 3679..377C, 398F..3AC7, 3C59..3D54, 3F77..3F9C, 3FE5..40E9, 4107..411C.

| Function | Address | Places inside |
|---|---|---|
| `count_material` | 3679..36FC | 368D the end of a rank (the bytes beside the board); 3697 the piece's value by its kind |
| `open_files` | 4026..4084 (white), 408A..40E8 (black) |  |
| `each_pawn` | 3FE8 | 3FF9 the next occupied square (a byte of even parity, not 0, ends a rank |
| `king_not_castled` | 39B7..39EC (white) and 39FD..3A34 (black) |  |
| `corners` | 3A7B..3AC1 |  |
| `kings_and_pawns` | 398F | 3A38 both kings moved, on different wings; 3AC2 |
| `ending` | 3C70 | 3C59; 6600; 6610; 3CD8 the losing king's square; 3CF6 |
| `pawn_files` | 3F77 |  |
| `setup_evaluation` | 3679 | 372D; 4113; 3750; 3FE5 the passed pawns; 4107 |

### `tables.c`

Lang's code: 361C..3678, 377D..398E.

| Function | Address | Places inside |
|---|---|---|
| `value_rows` | 3648 |  |
| `setup_piece_values` | 3621 |  |
| `piece_values_plain` | 361C |  |
| `setup_piece_table` | 3958 |  |
| `bishop_table` | 3942 |  |
| `setup_piece_tables` | 390A, 3911 |  |
| `pawn_bonus` | 384B, 385A |  |
| `setup_opening_tables` | 377D | 37D5 the pieces on their squares |
| `square_table` | 3896 |  |
| `setup_square_tables` | 3869, 386E |  |
| `rows_by_bits` | 38F1 |  |
| `setup_square_tables_bits` | 38B7, 38BF |  |

| Address | What it does |
|---|---|
| 361C | 3621 with the style 0, for the game loop (piece_values_plain()) |
| 3621 | the piece values at 6100 (the words from 082E, each by rows of eight squares: 3648), then 5A62, 5A64 and the tables at 6200 and 62E0 cleared |
| 377D | 3911, then in the opening (7260 below 15h) the corrections for the pieces still on their squares, and those for the pawns on 5BC6.. and 5B26.. |
| 3869 | the square tables of 6200 from 08D9 (3896), then the corrections from 084C (and, mirrored, for black) |
| 386E | the same from 08E1 |
| 38B7 | 3896 from 08F1, then 2 and 4 added in the rows by the files of the pawn masks 5A53/5A55 (and negated, 5A5C/5A5A: 38F1) |
| 38BF | the same from 08E9 with 1 and 3 |
| 390A | the tables of the pieces at 6100, 6300, 6400 and 6500 (3958, 3942) from the rows and ranks at 08D1.. |
| 3911 | the same from 08A1.. and 0899.. |
| 3958 | a table of 8 ranks: for each square the row's value + the rank's + a base and the style; and its negation, mirrored |
| 3C5A | the king's table at 6600 (3958) from the rows at 0921 and the ranks at 08D1 (psion_engine/kings.c) |
| 3C62 | the same from 08D1 and 0909 |

### `kings.c`

Lang's code: 3AC8..3C58, 3C5A..3C6F.

| Function | Address | Places inside |
|---|---|---|
| `list_into_table` | 3B2A |  |
| `setup_king_list_a` | 3B22 |  |
| `setup_king_list_b` | 3B27 |  |
| `list_score` | 3B53 |  |
| `setup_king_score_a` | 3B4B |  |
| `setup_king_score_b` | 3B50 |  |
| `file_ahead` | 3BD5 (white: less), 3C3C (black: more) |  |
| `shelter_pawn` | 3BA5, 3C0C |  |
| `shelter` | 3B8B, 3B94, 3BF2, 3BFB |  |
| `setup_castled_white` | 3AC8 |  |
| `setup_castled_black` | 3AF6 |  |
| `setup_king_table_a` | 3C5A |  |
| `setup_king_table_b` | 3C62 |  |

| Address | What it does |
|---|---|
| 3AC8 | the white king castled (or moved: bit 2 of its code; the king at `king`, bit 3 its wing): its shelter (3B94 or 3B8B), then the corrections of the list at 088C or 087F (3B27, 3B22), and more when the pawn on 5BCC has moved |
| 3AF6 | the same for black (3BFB or 3BF2, 5B2C) |
| 3B22 | the list at 087F: pairs of a value and a square, ending in 0, added to the table at 6200 (white) or subtracted at the mirrored square +10h (black) |
| 3B27 | the same with the list at 088C |
| 3B4B | what the list at 087F scores for the pawns in place, less 9 (pairs: a value and a square, or a square whose pawn gives one less, then a second value and square) |
| 3B50 | the same with the list at 088C |
| 3B8B | the white king's shelter on the queen's side (5BC0..): the pawns' squares and the squares ahead of them less (3BA5) |
| 3B94 | the same on the king's side (5BCA..) |
| 3BA5 | for the pawn's square: 2 less in five tables, 1 in a sixth, and along the three files ahead (3BD5) |
| 3BD5 | from the square by a step, until a piece other than a pawn, or a second pawn: 2 less at two tables from each square |
| 3BF2 | the black king's shelter on the queen's side (5B20..), adding |
| 3BFB | the same on the king's side (5B2A..) |
| 3C5A | the king's table at 6600 (3958) from the rows at 0921 and the ranks at 08D1 |
| 3C62 | the same from 08D1 and 0909 |

### `pawns.c`

Lang's code: 3D55..3F76, 3F9D..3FE4, 40EA..4185.

| Function | Address | Places inside |
|---|---|---|
| `setup_pawn_pattern` | 3D55 |  |
| `setup_pawn_pairs` | 3D74 | 3D8C |
| `setup_pawn_neighbours` | 3DA7 | 3DE6 |
| `setup_passed_pawn` | 3E00 | 3E4F; 3E54 the enemy king's distance to the last square, against the pawn's to it; 3E87 the value; 3EA1 the pawn's square, and the squares behind it (the tables at 6200, 6400, by square); 3EE6 the neighbours; 3F4E around the square in front, by the steps at 0876 |
| `setup_pawn_file` | 3F9D | 3FC7 |
| `file_groups` | 4148 |  |
| `setup_file_tables_at` | 411D | 4128 |
| `setup_file_tables` | 40EA |  |

| Address | What it does |
|---|---|
| 3D55 | from a list (a value a square, ending in 0, negated for black): the value added at the table + the square, and at its three images by the rotation of its low byte by 4 and its xor with EEh; the square two on for each |
| 3D74 | the pairs of squares of a list (a word; then three bytes, squares to compare the king's with): if the king is on one of them, 10 more in 6300 and 10 less in 6310 at both squares of the pair; tried again for the mirrored king and pair |
| 3DA7 | a pawn's neighbours: 1 (or -1 for black) more at the tables 0B20/0700 (0AF0/0710 for black) around it, as far as the squares beside it are empty or hold pawns |
| 3E00 | a passed pawn (no enemy pawn ahead of it, or beside the squares ahead): its value by the distance of the enemy king and by 7059, the squares ahead of it, its neighbours, and the squares of the table at 0876 around the square in front of it |
| 3F9D | the square, unless it holds a piece other than a pawn, or a pawn beside a pawn: v added in the table, and beside it as far as the squares there are empty or hold pawns |
| 40EA | the tables at 6C00, 6B00 and 6A00, indexed by a byte of eight files' bits: 6C00 by the groups of adjacent bits (a value for a group's first bit, 2 more for each further one), 6B00 and 6A00 (4148) from the values per file for the kings' wings (0929 or 0931) and at 0950 |
| 4148 | a table by a byte of eight files' bits: the values per file for each group of adjacent bits, less the value for each gap between groups, less one more after the first; at least 0 |

### `movegen.c`

Lang's code: 30B0..33D8.

| Function | Address | Places inside |
|---|---|---|
| `en_passant` | 312D |  |
| `promotions` | 32E0 |  |
| `slider` | 3146, 314B, 3153 |  |
| `leaper` | 31C8 |  |
| `pawn_captures` | 3236..3271 |  |
| `pawn_capture_promotions` | 32A2..32C5 |  |
| `pawn` | 3213 |  |
| `king` | 3320, 3325 |  |
| `generate` | 30B4 |  |
| `gen_moves_except` | 30B4 |  |

### `makemove.c`

Lang's code: 1BEE..1EA1, 1FB8..2069.

| Function | Address | Places inside |
|---|---|---|
| `unmake_records` |  | 201D a promotion taken back; 2011 |
| `not_legal` | 1C1F |  |
| `answer_check` | 1C22 | 1BEE does the move block the checker's line to the king? (The king's board address |
| `take_back` | 1E1B |  |
| `promote` | 1D01 | 1D3F |
| `move_piece` | 1CCD | 1D7A an ordinary move |
| `king_attacked` | 1E20 |  |
| `line_opened` | 1DBF |  |
| `record_move` | 1DE0 | 1E68 no special move in between |
| `play` | 1C63 | 1DBC irreversible |
| `make_any` | 1C5C |  |
| `make_move` | 1C5C |  |
| `unmake_move` | 1FB8 |  |

### `attacks.c`

Lang's code: 1EA4..1FB7.

| Function | Address | Places inside |
|---|---|---|
| `neighbours` | 1EC2 |  |
| `knight` | 1FA0 |  |
| `pawn` | 1F28 |  |
| `psion_attacks_add` | 1F16 | 1F72, 1F96; 1EA4, 1EB4 the king's square counts in the other side's table; 1F08, 1F1E |
| `psion_attacks_remove` | 1F4A | 1F7E, 1F8A; 1EEC, 1EDA also the sliders' attacks on the square, cleared; 1F64, 1F52 |

### `attacked.c`

Lang's code: 1B1D..1BED.

| Function | Address | Places inside |
|---|---|---|
| `walk_from` |  | 1B71; 1B76 the next square of the list and the piece on it; 1BC2 a knight (no step) or a pawn (a step); 1BAD a pawn attacks only forwards; 1BD7 the king; 1B93 a slider; 1BCF |
| `attacked_by_list` | 1B69 |  |
| `attacked_more` | 1B6F |  |
| `attacked_by_side` | 1B4B | 1B6B the squares from there |
| `attacked_square` | 1B46 |  |
| `gives_check` | 1B1D |  |

| Address | What it does |
|---|---|
| 1B46 | attacked_square(): whose pieces from the colour on it |
| 1B4B | attacked_by_side(): the colour given |
| 1B69 | attacked_by_list(): the list from its head (40h on is the squares) |
| 1B6F | attacked_more(): on from where the walk stopped (a second one) |
| 1B1D | gives_check(): whether the move at its entry gives check, and double check: flags written into the entry |

### `escape.c`

Lang's code: 206B on (the last entry is 223D).

| Function | Address | Places inside |
|---|---|---|
| `pinned` | 2162 |  |
| `king_escape` | 20B2 | 2103 the king can go there |
| `capture_checker` | 2117 | 2137 only the king attacks it |
| `en_passant_reply` | 2211 |  |
| `block` | 223D | 225F an empty square; 2277 the side's other pieces that attack the square |
| `interpose` | 21BA | 21FA the checking piece is next to the king |
| `check_reply` | 206B |  |

| Address | What it does |
|---|---|
| 206B | any reply, trying the ways below in an order that depends on the check (a double check: only the king) |
| 20B2 | a king move to a square that is not attacked (the king is taken off its square meanwhile, so that it does not block) |
| 2117 | taking the checking piece, with a piece that is not pinned, or with the king if the piece is not defended |
| 21BA | putting a piece between the king and a checking slider |
| 2211 | taking a checking pawn en passant |
| 223D | whether a piece that is not pinned can move to a square |
| 2162 | whether the piece on a square is pinned to its king |

### `helpers.c`

Lang's code: 0D49..0D8B, 28D2..2973.

| Function | Address | Places inside |
|---|---|---|
| `index_square` | 0D74 |  |
| `next_ply` | 28D2 |  |
| `square_tables` | 28FC | 2923; 2904 |
| `copy_board` | 2956 |  |
| `search_start` | 2937 |  |

| Address | What it does |
|---|---|
| 0D80 | a square of the word board (5B00, 0x88, two bytes a square) as 0..63: AL = (AL/2 & 7) + (AL/4 & 38h) |
| 0D74 | the other way round: AL = (2*AL & 0Eh) + (4*AL & E0h) |
| 0D49 | clear the square AL (of the word board) in the copy at 5A00 |
| 28D2 | one ply deeper: the move at SI (two words) to 5A6E, the side to move (5A72) changed, the ply (7260) counted, and the next entry of the per-ply flags (7264); 5A73 counts the plies since the last one with any of the flags 1111h |
| 28FC | the tables at 6800, 6900 (the square's rank and file properties, from the table at 06EC) and 6D00 (whether a byte is a square of the 0x88 board) |
| 2937 | the start of a search: the ply and the side to move saved (7256, 7258), the per-ply flags reset, and the board copied to 7216 |
| 2953 | the board copied to 5A00 |
| 2956 | the board copied (64 bytes, rank by rank) |

### `board.c`

Lang's code: 33D9..3510.

| Function | Address | Places inside |
|---|---|---|
| `put_pieces` | 3483 |  |
| `setup_board` | 3407 |  |
| `new_board` | 33D9 |  |

| Address | What it does |
|---|---|
| 33D9 | a new game: the start position on the game's board (5A00, 64 bytes, a8 first; FFh after it), then 3407 |
| 3407 | the search board (5B00, 0x88 words: the piece's code, and its slot in the piece lists) from the game's board: the lists of the white (6720 down) and black (67A0 down) pieces, the kings first, then by kind (3483); the attack tables (5C80..607F) and the pawns' file masks (5A52..5A61) built anew, the material (5A42); the lists' ends in 5A44/5A46 (and, without the pawns, 5A48/5A4A), here slot numbers |

### `book.c`

Lang's code: 423F..4372, 4373..438F.

| Function | Address | Places inside |
|---|---|---|
| `origin` | 4373 |  |
| `same_path` | 42CD..4312 |  |
| `candidate` | 4313..4370 |  |
| `past_subtree` | 4285 |  |
| `next_entry` | 4272 |  |
| `book_move` | 4249 | 4299 down from the entry while its moves were played; 42CD a candidate |

### `game.c`

Lang's code: 23B5..2660, and what is noted below.

| Function | Address | Places inside |
|---|---|---|
| `user_time` | 0987 |  |
| `record_move` | 0C26 |  |
| `turn_begins` | 240B, 240E | 241D |
| `new_game` | 23D1 | 08DC the game before it, ended; 23FA; 2405 |
| `set_up` | 2621, 267A | 23FA |
| `users_turn` | 24AD | 0D8C the root moves scored (0D92, with 1633 for the root's ply); 248E no legal move; 2547 |
| `user_entry` | 0599, 075C |  |
| `play` | 2606, 244D, 241D |  |
| `psion_game_start` | 23B5 | 23B5 the board, all off |
| `psion_game_play` | 2606; 244D right after a think | 24D7 |
| `psion_game_think` | 244A | 244A |
| `play_found` | 244D |  |
| `psion_game_move_now` | 0662 |  |
| `psion_game_clock` | 0B7B | the search's time in ms, not once per second |
| `poll_adapter` | 0632 | where Psion read its keyboard |

| Address | What it does |
|---|---|
| 23B5..2660 | Lang's game loop: the start (23B5), a new game (23D1), a move played (240B, 241D), the call of the search (244A) and Psion's move (244D), the user's turn (24AD), the user's move (2606) |
| 0599, 075C | a move typed, found in the list of the legal moves; the piece of a promotion |
| 08DC | a new game ('$'), before 23D1 |
| 2621, 267A | set-up mode: a piece put, the end |
| 0B7B | during a search: the clock |

### `report.c`

Where Lang's code wrote what the reports now tell: 043E, 0AEF.

| Function | Address | Places inside |
|---|---|---|
| `line_found` | 043E, 0AEF | Psion's copy for its display, gone |

## The variables

By the structure and field (`psion_engine/vars_position.h`,
`vars_searcher.h`, `vars_engine.h`).

| Field | Address |
|---|---|
| `pos_state.king_white` | 5A62 |
| `pos_state.king_black` | 5A64 |
| `pos_state.side` | 5A72 |
| `pos_state.reversible` | 5A73 |
| `pos_vars.balance` | 5A42 |
| `pos_vars.first` | 5A44 white, 5A46 |
| `pos_vars.head` | 5A48, 5A4A |
| `pos_vars.king_at` | 5A4C |
| `pos_vars.pawn_files` | 5A50 |
| `pos_vars.pawn_score` | 5A60 |
| `pos_vars.last_file` | 5A61 |
| `scratch.skip` | 06FC |
| `scratch.unused_06fe` | 06FE |
| `scratch.slider` | 0700 |
| `scratch.mine` | 0702 |
| `scratch.theirs` | 0704 |
| `scratch.threat_sq` | 0706 |
| `scratch.mark` | 0708 |
| `scratch.marks` | 0709 |
| `game_vars.start_ply` | 7256 |
| `game_vars.start_side` | 7258 |
| `game_vars.unused_7259` | 7259 |
| `game_vars.level` | 725A |
| `game_vars.unused_725b` | 725B, 725C |
| `game_vars.unused_725d` | 725D |
| `game_vars.easy` | 725E |
| `game_vars.ply` | 7260 |
| `game_vars.unused_7262` | 7262 |
| `game_vars.level_time` | 7263 |
| `game_vars.history_end` | 7264 |
| `game_vars.time_default` | 7266 |
| `game_vars.time_used` | 7268 |
| `state.unused_5a62` | 5A62, 5A64 |
| `state.sorted_plies` | 5A66 |
| `state.step` | 5A67 |
| `state.move_back` | 5A68 |
| `state.own_search` | 5A6B |
| `state.step_go_on` | 5A6C |
| `state.time_up` | 5A6D |
| `state.last` | 5A6E |
| `state.unused_5a72` | 5A72, 5A73 |
| `state.last_score` | 5A76 |
| `state.time_normal` | 5A78 |
| `state.time_most` | 5A7A |
| `state.search_time` | 5A7C |
| `search_misc.unused_7136` | 7136, 7138 |
| `search_misc.window_low` | 713A |
| `search_misc.pondered` | 713C |
| `search_misc.clock_on` | 713F |
| `search_misc.phase` | 714A |
| `search_misc.budget` | 714C |
| `search_misc.random` | 714E |
| `counts.minors` | 7050 |
| `counts.balance` | 7052 |
| `counts.style` | 7054 |
| `counts.changed` | 7055 |
| `counts.last_minor` | 7056 |
| `counts.pawns` | 7058 |
| `counts.kinds` | 7059 |
| `search_vars.killer` | 6FFE |
| `search_vars.bounds_place` | 704A..704F |
| `search_vars.counts` | 7050..7059 |
| `search_vars.w` | 7076..7135 |
| `search_vars.vars` | 7136..7161 |
| `book_vars.choice` | 2640 |
| `book_vars.list_end` | 2642 |

The arrays and tables, with the macro that reaches them:

| Object | Address |
|---|---|
| the board (`CELL`): a word a square, `5B00` + the square; its guards from `5ABA` and to `5C45` | 5ABA..5C45 |
| the sliders' attacks (`RAYS`), + the square: white, black | 5C80, 5C90 |
| the attack counts (`ATTACKS`), + the square: white, black | 5E00, 5F80 |
| the evaluation's tables: the pieces' values by square, a row of 20h bytes a rank, white's words then (+ 10h) black's: knights, pawns, bishops, rooks, queens, kings | 6100, 6200, 6300, 6400, 6500, 6600 |
| the exchanges' tables, by an attack count: the least piece's value, the count without it | 6800, 6900 |
| the pawns' file tables, by a byte of file bits: black's groups, white's groups, the passed pawns' groups, the files next to pawns | 6A00, 6B00, 6C00, 6D00 |
| the piece lists (`PIECES`): white, black; in each the handlers (evaluation, generator), the squares (+ 40h), the flags (+ 60h) | 6700, 6780 |
| the game's board (`GAME_BOARD`) | 5A00..5A41 |
| the ply's routines (`PLY_ROUTINE`), + the ply counter | 5A92..5AB9 |
| the root moves' table (`ROOTS`) | 6E00..6FFB |
| the killers (`KILLER`), + the ply counter | 6FFE |
| the bounds (`BOUND`), + the ply counter; the root's score | 704A; 704E |
| the ply counter (`PLY2`), then the lists' bases (`LIST_BASE`) | 7076, 7078.. |
| the plies' lines (`LINE`), 9 words a ply; the root's | 7090; 70A2 |
| the position the search started from | 7216..7255 |
| the history (`HIST`); its start mark, the first move | 7272..7AFF; 7274, 7276 |
| the user's move list, down from 7C32; the list of the last search | 7B00..7C35; 7C78..7E77 |
| the search's move lists, down from 9074 | 7B00..9077 |
| the book's path (`BOOK_PATH`) | 8878..88B7 |
| the sub-search's sorted list, and its stop word | 03E0..0407, 03DC |

## Lang's constant data

In `psion_engine/data.c`, which held `0360`..`263F` as one block until
phase 45; since then it holds the tables below as named arrays (`data.h`).

| Table | Address |
|---|---|
| the promotions' letters, and their bits | 0360, 0364 |
| the depth budget for each step | 0408 |
| the levels' time per move | 0417 |
| the plies' routines, a row for each value of the step's low bits | 0416 + 10h * bits |
| the lines between squares, by their difference: the step, the kinds of pieces that move along it | 055C, 055D |
| the file bits | 065C |
| the king's steps | 067A |
| set-up mode's letters and pieces | 06DE, 06E5 |
| the exchanges: attack counts and the least piece | 06EC |
| the generator's steps: queen, bishop, rook, knight, king | 0717, 0719, 071B, 071E, 0726 |
| the back ranks: black's, white's | 072E, 0736 |
| the pieces, 8 bytes a code: the handlers, the kind of attack, the values' table | 073E |
| the pins, 8 bytes a code: the attack table, the steps, the handler, the weight | 077E |
| the values of the pieces after the knight's | 082E |
| the pawn storms' squares: the king on the queen's side, the king's | 0834, 083D |
| the material by kind | 0846 |
| the centre pawns' corrections | 084C |
| the bishop and knight ending's corners: pairs, patterns | 0862, 0867; 086C, 0873 |
| the squares around a passed pawn's front | 0876 |
| the kings' shelter: the queen's side, the king's | 087F, 088C |
| rows and ranks of the pieces' tables | 0899..08D8 |
| ranks of the pawns' table | 08D9, 08E1, 08E9, 08F1 |
| rows and ranks of the kings' tables | 08F9, 0901, 0909, 0911, 0921 |
| the pawns' files: by the king's wing, the late middle game's, the ending's | 0929, 0931; 0939; 0941 |
| the gaps between pawns: the ending's, the others' | 0948, 0950 |
| the opening book | 095C..263F |
