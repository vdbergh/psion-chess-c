# Strict mode

Started with `--strict`, the engine plays exactly as Psion Chess 2.13,
including the small bugs found during porting. It then behaves as
psion-uci, the earlier project that ran the original program under
DOSBox. The port is checked against psion-uci in this mode (`make
validate`, [uci.md](uci.md#validation)).

Without `--strict` (the default) the engine differs from Psion in the
points below. The search is Psion's either way, and plays as strongly:
a match of 1,200 games showed no difference in strength
([strength.md](strength.md)).

Until 2026-12-22 (v4.4) strict mode was the UCI option `Keep State`.

## What strict mode changes

| | Default | `--strict` (Psion 2.13) |
|---|---|---|
| A search | stands on its own: the same `position` and `go` give the same search whatever came before (the book's choice aside, which is random) | depends on the searches before it in the process, even through new games |
| The opening book's choice | random: a fresh random number before each search | random: Psion's random number, counted on from search to search and by the time waited |
| A FEN's move number | counts: the evaluation's opening term (the first ten moves) is on for a FEN up to move 10 (move 1 is taken as not known) | ignored: Psion's set-up mode takes every position as at move 11, so a FEN in the opening is searched without its opening term |
| The book after a FEN | used when the position is in the book (set up as the start position and the book's moves to it) | not used |
| `go searchmoves` | the move is one of those given | ignored |
| The node count (`info ... nodes`, `go nodes`) | the moves made | Psion's writes to its search board, halved (about 3% more) |
| The principal variation | to the deepest ply searched (up to 20 moves) | 8 moves at most |
| A promotion in the principal variation | the piece of Psion's move | the first of q, n, r, b with which the rest of the line works, as psion-uci guessed it |
| The move to ponder on | the second move of the line of the move played (of an earlier iteration after a fail high), or the book's reply to a book move | the second move of Psion's last line: none after a book move or a fail high |
| A threefold repetition | by the rules: the same position, side to move, and castling and en passant rights | the same position and side to move, whatever the rights |
| The fifty-move rule | counted from the halfmove clock of a FEN | counted from 0 after a FEN |
| Insufficient material (kings only, or with one minor piece, or bishops on one colour) | a draw | Psion plays on |
| At a draw | the engine says why (`info string Draw by the rules (threefold repetition)`, `(fifty-move rule)` or `(insufficient material)`) and plays a move all the same, for a GUI that leaves the draw to a claim (bug 8) | Psion declares the draw itself and refuses to play on: `info string Game over (Psion shows DRAW)` and `bestmove 0000` |
| The bugs of [bugs.md](bugs.md) that change a search | fixed | as in Psion |

In both modes a GUI that asks for a move after a mate or a stalemate
gets `bestmove 0000`.

## In more detail

**State between searches.** In Psion the killer moves and the random
number carry over from one search to the next, so a search depends on
everything the program did before it. In strict mode they do, and the
engine also does what Psion does while it waits for the user's move
(it scores the legal moves and looks for a hint). By default each search
starts from empty killers and a fresh random number. The random number
decides only among the book's moves (and at Psion's level 0, which the
UCI program does not use), so apart from the book's choice a search
depends only on what it is given. See
[engine.md](engine.md#what-a-search-inherits).

**Principal variations.** Lang's search keeps a line of at most 8 moves.
By default the engine keeps longer lines beside his, to the deepest ply;
their first 8 moves are his line, and the search is unchanged.

**The end of the game.** Psion ends the game itself after a threefold
repetition or 50 moves without a capture or pawn move, and then takes no
more moves. Its repetition test ignores castling and en passant rights,
so in very rare cases it declares a draw too early, for example after a
rook has moved away and back and lost its castling right (bug 1 of
[bugs.md](bugs.md)). Its set-up mode starts the fifty-move count at 0,
so the halfmove clock of a FEN is ignored. By default Psion's verdict is
ignored and the game ends by the rules.

**Bugs.** The fixes of [bugs.md](bugs.md) that can change a search are
off in strict mode; at present that is bug 2 (a king can move next to
the other king, deep in the search). The fixes that change no search
that did not crash (the handling of a captured king, and the larger move
lists of bugs 3 and 4) are on in both modes. Of bug 5's fix, the poll at
the end of an iteration that has not polled is strict mode's; by default
the search ends there instead, complete.

**Node counts.** By default a search's node count is the number of
moves it made (not those refused because they leave the king in check).
In strict mode it is counted as psion-uci counts it: Psion's writes of 0
to its search board, two per node, about 3% more; the difference of the
halved totals, which can be one more or less.
