# Strength

**On the CCRL Blitz scale, v4.3 with its defaults rates 2062 ± 19**
(December 2026). v4.2.1 rated 2043 ± 19 and v4.0 1974 ± 19 in the same
match, and psion-uci v3.6.3 1782 ± 23, measured the same way (in psion-uci's
docs/strength.md; that repository is now private).
The search is Psion's in all four; the differences come from speed.
Two development versions after v4.3 (below) rate 2054 ± 19
(v4.3-12-gdec0db6) and 2061 ± 19 (v4.3-30-gab7d05b), v4.4 2060 ± 20,
v4.5 2056 ± 20 and v4.7 2062 ± 19: no measurable change.

## The matches

Eight gauntlets, v4.0, v4.2.1, v4.3, v4.3-12-gdec0db6,
v4.3-30-gab7d05b ("v4.3-12" and "v4.3-30" below), v4.4, v4.5 and v4.7, against four engines from the CCRL Blitz list of 28 November
2026, with the same settings:

- **Games:** 300 against each opponent, 1,200 in all.
- **Openings:** `8moves_v3.pgn`, 150 openings per opponent, each played
  with both colours. The same random seed (`-srand 20261201`), so all
  matches played the same openings with the same colours against the
  same opponents.
- **Hardware:** five games at a time on a Ryzen 5 PRO 230 (12 threads).
- **Software:** cutechess-cli 1.2.0. The opponents ran with Hash 128,
  where they have the option.
- **Time control:** 78.3+0.65, which is CCRL's 2'+1" scaled by
  Stockfish 10's `bench`. `bench` takes 1,340 ms on this machine (five
  at a time) and 2,054 ms on CCRL's i7-4770K. This is the same time
  control as the v3.6.3 match.

Each entry is the score, then the performance.

| Opponent | CCRL Blitz | v4.7 | v4.5 | v4.4 | v4.3-30 | v4.3-12 | v4.3 | v4.2.1 | v4.0 |
|---|---|---|---|---|---|---|---|---|---|
| micro-Max 4.8 | 1853 | 75.0%, 2044 | 71.5%, 2013 | 73.0%, 2026 | 74.7%, 2041 | 76.7%, 2060 | 75.8%, 2052 | 72.3%, 2020 | 61.8%, 1937 |
| Rustic Alpha 3.0.0 | 1792 | 78.0%, 2012 | 77.0%, 2002 | 80.2%, 2035 | 79.2%, 2024 | 77.7%, 2009 | 78.3%, 2015 | 78.2%, 2014 | 72.7%, 1962 |
| Stash 14.0 | 2057 | 50.5%, 2060 | 55.2%, 2093 | 49.8%, 2056 | 51.8%, 2070 | 48.0%, 2043 | 50.8%, 2063 | 46.2%, 2030 | 36.7%, 1962 |
| BBC 1.1 | 2018 | 62.8%, 2109 | 59.8%, 2087 | 62.7%, 2108 | 60.3%, 2091 | 60.5%, 2092 | 61.3%, 2098 | 60.5%, 2092 | 51.7%, 2030 |
| All four | | 66.6%, **2062** | 65.9%, **2056** | 66.4%, **2060** | 66.5%, **2061** | 65.7%, **2054** | 66.6%, **2062** | 64.3%, **2043** | 55.7%, **1974** |

## How the ratings were computed

- **Main fit:** the rating is the maximum-likelihood fit with the four
  opponents as fixed anchors, as Ordo computes it.
- **Error:** the error is a 95% interval from a bootstrap over the 600
  opening pairs (the two games of an opening against one opponent are
  resampled together). It leaves out the anchors' own errors (± 16 to
  ± 20 on the CCRL list).
- **Check with loose anchors:** Ordo 1.2.6, with each anchor loose with
  its own CCRL error (`-y`) and the draw rate taken from the games
  (`-D`), gives 2054 ± 22 for v4.3-12, 2061 ± 22 for v4.3, 2043 ± 22
  for v4.2.1 and 1975 ± 21 for v4.0. Ordo treats the games as
  independent. The anchors move by at most 10 Elo; in all four matches
  BBC goes down (to 2011, 2011, 2009 and 2008). This check was not run
  for v4.3-30, v4.4, v4.5 and v4.7.
- **Agreement between opponents:** the four performances agree with one
  rating within their errors (about ± 40 each at 300 games). BBC's is
  the highest in all four matches, and again in v4.7's; in v4.5's,
  Stash's is the highest and BBC's next.

## v4.2.1 against v4.0

Since both matches played the same games (openings, colours,
opponents), they can be compared game by game. v4.2.1 scored 771.5
points, v4.0 668.5: **+62 ± 24 Elo** (95%; the error from the spread of
the per-opening differences, converted at the score level of the two
matches). v4.0's 1974 plus this gain gives 2036, consistent with the
direct fit.

## v4.3 against v4.2.1

v4.3 plays the same moves as v4.2.1 in the same searches, only faster,
and the two matches again played the same games. v4.3 scored 799
points, v4.2.1 771.5: **+18 ± 21 Elo** (95%, computed as above). This is
not significant on its own, but it agrees with the two direct fits
(2062 and 2043). 713 of the 1,200 games had the same result.

## v4.3-12-gdec0db6 against v4.3

This version (phases 9 and 10 of [the plan](porting/plan.md)) makes each
search on its own: without Keep State (now `--strict`), the default, nothing is kept from
the searches before it. The match (20 and 21 December 2026) was played to
see whether that costs strength. It played the same games as v4.3's, and
scored 788.5 points against v4.3's 799: **−7 ± 17 Elo** (95%, computed as
above). There is no significant change. 869 of the 1,200 games had the
same result.

## v4.3-30-gab7d05b against v4.3

This version (21 December 2026, before phase 12 of the plan) was played
to catch bugs under game conditions rather than to measure strength. It
predates the fix of the user's move list (bug 4) and the fixes of bugs 1
to 3 of [bugs.md](bugs.md). It played the same games as v4.3's, and
scored 798 points against v4.3's 799: **−0.7 ± 17 Elo** (95%, computed
as above). 819 of the 1,200 games had the same result. It found no bug:
Psion lost no game other than on the board, and cutechess reported no
warning about it.

## v4.4 against v4.3

v4.4, the release binary (22 December 2026), makes each search on its
own like v4.3-12, fixes bugs 1 to 4 of [bugs.md](bugs.md), reports the
long principal variations and is built with link-time optimisation
(about 6% faster). It played the same games as v4.3's, and scored 797
points against v4.3's 799: **−1.3 ± 17 Elo** (95%, computed as above).
828 of the 1,200 games had the same result.

The fix of bug 1 shows in the games: Psion answered no position with
`bestmove 0000` and made no illegal move. 91 games were drawn by
threefold repetition, 78 by the fifty-move rule and 55 by insufficient
material, all by the rules.

## v4.5 against v4.3

v4.5, the release binary (22 December 2026), adds to v4.4 the ponder
move after a book move, draws by insufficient material, `go
searchmoves`, the `OwnBook` option, the book after a FEN, the FEN's
move number, and times kept in milliseconds; its node count is the
moves made. It played the same games as v4.3's, and scored 790.5
points against v4.3's 799: **−5.5 ± 17 Elo** (95%, computed as above).
833 of the 1,200 games had the same result.

Psion answered no position with `bestmove 0000` and made no illegal
move. 101 games were drawn by threefold repetition, 98 by the
fifty-move rule and 64 by insufficient material, all by the rules.

## v4.7 against v4.3

v4.7 (23 December 2026) is v4.6's engine after the clean-up of a code
review (phases 31 to 44 of the [plan](porting/plan.md)). Compared with
v4.5, it also has v4.6's random book, which here only matters once the
openings' 8 moves are played. It was built on the test machine
from the tag v4.7 (an ordinary `make`, not the release package). It
played the same games as v4.3's, and scored 799 points against v4.3's
799: **+0.0 ± 18 Elo** (95%, computed as above). 800 of the 1,200
games had the same result.

Psion made no illegal move and lost no game on time. 87 games were
drawn by threefold repetition, 80 by the fifty-move rule, 72 by
insufficient material and 3 by stalemate, all by the rules.

## Games not decided on the board

**v4.7's match:** the opponents lost 17 games other than on the board:

- BBC 1.1 lost 8 on time.
- micro-Max lost 7 by a stalled connection.
- micro-Max claimed twice that a legal move of Psion's was illegal,
  and cutechess gave both games to Psion (both moves checked with
  python-chess):
  - game 442, Kd5-d6 out of the check Ba2+: micro-Max was winning (queen
    and bishop against the bare king, +11.9), so Psion gained a point;
  - game 897, Qd6xa6, taking the queen that gave check: Psion was
    winning (+5.8).

Psion had no time losses, stalls or illegal moves. Without these 17
games, the rating is 2058 ± 19.


**v4.5's match:** the opponents lost 18 games other than on the board:

- BBC 1.1 lost 11 on time.
- micro-Max lost 5 by a stalled connection and 1 on time.
- micro-Max again claimed in game 522 that Psion's Ke7-d6 was illegal;
  the move was legal, and cutechess gave the game to Psion, which was
  well ahead (+6.7).

Psion had no time losses, stalls or illegal moves. Without these 18
games, the rating is 2051 ± 20.

**v4.4's match:** the opponents lost 17 games other than on the board:

- BBC 1.1 lost 9 on time.
- micro-Max lost 5 by a stalled connection and 1 on time.
- micro-Max claimed twice (games 522 and 538) that Psion's Ke7-d6 was
  illegal. Both moves were legal king moves, and cutechess gave the
  games to Psion. In the first Psion was a rook up; the second was a
  dead draw (king and knight each), so Psion gained half a point there.
  No earlier match had such a claim.

Psion had no time losses, stalls or illegal moves. Without these 17
games, the rating is 2056 ± 20.

**v4.3-30-gab7d05b's match:** the opponents lost 18 games other than on
the board:

- BBC 1.1 lost 8 on time.
- micro-Max lost 9 by a stalled connection and 1 on time.

Psion had no time losses, stalls or illegal moves. Without these 18
games, the rating is 2057 ± 19.

**v4.3-12-gdec0db6's match:** the opponents lost 15 games other than on
the board:

- BBC 1.1 lost 9 on time.
- micro-Max lost 6 by a stalled connection.

Psion lost one: game 378, against micro-Max, where it stopped with an
engine fault with mate in one on the board: the user's move list
overflowed (bug 4 in [bugs.md](bugs.md), fixed since; v4.3 has it too).
Psion had no time losses, stalls or illegal moves. Without these 16
games, the rating is 2051 ± 19 (Ordo with loose anchors: 2051 ± 21).

**v4.3's match:** the opponents lost 16 games other than on the board:

- BBC 1.1 lost 8 on time.
- micro-Max lost 1 on time and 6 by a stalled connection.
- Stash 14.0 lost 1 on time.

Psion had no time losses, stalls or illegal moves. Without these 16
games, the rating is 2058 ± 19 (Ordo with loose anchors: 2057 ± 21), so
they are worth about 4 Elo.

**v4.2.1's match:** the opponents lost 10 games other than on the board:

- BBC 1.1 lost 7 on time.
- micro-Max lost 1 on time and 2 by a stalled connection.

Psion lost one: game 54, against Stash, where its repetition test
declared a draw the rules do not (it ignores en passant rights; bug 1 in
[bugs.md](bugs.md)) and it answered `bestmove 0000`, scored as an
illegal move. All versions do this. Psion had no time losses or stalls.

Without these 11 games, the rating is 2040 ± 19 (Ordo with loose
anchors: 2041 ± 21). So they are worth about 3 Elo.

**v4.0's match:** the opponents lost 15 games other than on the board:
BBC 11 on time; micro-Max 3 on time and 1 by a stalled connection.
Psion had no time losses, stalls or illegal moves. Without these 15
games, the rating is 1969 ± 19 (Ordo with loose anchors: 1970 ± 20).

In all the matches BBC also sent PVs with illegal moves, which cutechess
reports as warnings and which don't affect the games.

## Why the ports are stronger

The search is the same as psion-uci's, and `make validate` checks that
it makes the same moves in the same searches. The time management is
also the same: time is counted in Psion seconds, with the same clock
factor.

The difference is speed. v4.0 searches about 6 to 10 times as many
nodes per second as Psion under psion-uci's emulation (see
[uci.md](uci.md)), so in the same time it searches deeper. That is
roughly three doublings of speed, and 190 Elo over v3.6.3 is in line
with that.

v4.2.1 searches about 1.7 times as many nodes per second as v4.0: its
engine keeps Psion's data in C objects instead of the 64 KB segment of
the emulated PC, so most accesses no longer go through the machine
model ([data.md](porting/data.md)). That is about three quarters of a doubling,
and the measured +62 ± 24 Elo fits.

v4.3 is about 1.3 times as fast as v4.2.1 in the middle game and up to
1.45 times in endings ([releases/v4.3.md](releases/v4.3.md)): the last
of the 8086 model is gone. That is less than half a doubling; at the
rate v4.2.1's gain suggests (about 80 Elo a doubling) it would be worth
some 30 to 40 Elo. The measured +18 ± 21 is consistent with that.
