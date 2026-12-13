# Strength

**On the CCRL Blitz scale, v4.0 with its defaults rates 1974 ± 19**
(December 2026). That is about 190 Elo above psion-uci v3.6.3, measured
the same way at 1782 ± 23 (psion-uci's
[docs/strength.md](https://github.com/vdbergh/psion-chess/blob/main/docs/strength.md)).

## The match

A gauntlet against four engines from the CCRL Blitz list of 28 November
2026:

- **Games:** 300 against each opponent, 1,200 in all.
- **Openings:** `8moves_v3.pgn`, 150 openings per opponent, each played
  with both colours.
- **Hardware:** five games at a time on a Ryzen 5 PRO 230 (12 threads).
- **Software:** cutechess-cli 1.2.0. The opponents ran with Hash 128,
  where they have the option.
- **Time control:** 78.3+0.65, which is CCRL's 2'+1" scaled by
  Stockfish 10's `bench`. `bench` takes 1,340 ms on this machine (five
  at a time) and 2,054 ms on CCRL's i7-4770K. This is the same time
  control as the v3.6.3 match.

| Opponent | CCRL Blitz | Psion's score | Performance |
|---|---|---|---|
| micro-Max 4.8 | 1853 | 61.8% | 1937 |
| Rustic Alpha 3.0.0 | 1792 | 72.7% | 1962 |
| Stash 14.0 | 2057 | 36.7% | 1962 |
| BBC 1.1 | 2018 | 51.7% | 2030 |
| All four | | 55.7% | **1974** |

## How the rating was computed

- **Main fit:** the rating is the maximum-likelihood fit with the four
  opponents as fixed anchors, as Ordo computes it.
- **Error:** the error is a 95% interval from a bootstrap over the 600
  opening pairs. It leaves out the anchors' own errors (± 16 to ± 20 on
  the CCRL list).
- **Check with loose anchors:** Ordo 1.2.6 gives 1975 ± 21. Here each
  anchor is loose with its own CCRL error (`-y`), and the draw rate is
  taken from the games (`-D`). Ordo treats the games as independent. The
  anchors move by at most 10 Elo: BBC goes down to 2008 and micro-Max up
  to 1861.
- **Agreement between opponents:** the four performances agree with one
  rating within their errors.

## Games not decided on the board

The opponents lost 15 games other than on the board:

- BBC 1.1 lost 11 on time.
- micro-Max lost 3 on time and 1 by a stalled connection.

Psion had no time losses, stalls or illegal moves. BBC also sent PVs
with illegal moves, which cutechess reports as warnings and which don't
affect the games.

Without these 15 games, the rating is 1969 ± 19 (Ordo with loose
anchors: 1970 ± 20). So the forfeits are worth about 5 Elo.

## Why v4.0 is stronger than v3.6.3

The search is the same as psion-uci's, and `make validate` checks that
it makes the same moves in the same searches. The time management is
also the same: time is counted in Psion seconds, with the same clock
factor.

The difference is speed. The port searches about 6 to 10 times as many
nodes per second as Psion under psion-uci's emulation (see
[uci.md](uci.md)), so in the same time it searches deeper. That is
roughly three doublings of speed, and 190 Elo is in line with that.
