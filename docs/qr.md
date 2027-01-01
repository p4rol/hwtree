# The QR stream

The QR tab of the screen shows the boot messages as a stream of QR codes.
This document gives the format, for a program that reads the codes. No
such program comes with hwtree yet.

## The text

The text is the boot messages of the last boot: `dmesg.boot` from its last
`OpenBSD` line, or the message buffer when there is no `dmesg.boot`.
Without `-p`, private values are `(hidden)`, as in every other view.
`p` on the screen shows them, after a question, and the stream changes.

hwtree packs the text with zlib (RFC 1950, level 9) and cuts it into
pieces of equal size. Only the last piece can be shorter.

## The codes

Each piece is one QR code (ISO/IEC 18004) in byte mode. The code holds a
head of 7 bytes, then the piece:

| Byte | What it holds |
|------|---------------|
| 0 | The format of the stream: 1. |
| 1 | The number of the piece, from 0. |
| 2 | The number of pieces: 1 to 255. |
| 3–6 | The CRC-32 of the packed text, most significant byte first, as zlib's `crc32()` gives it. |

The CRC tells the codes of one stream from those of another. Once a
reader has all the pieces, it puts them in order, checks the CRC and
unpacks the text.

## The size of the codes

hwtree uses the highest QR version that fits the window, up to version
10, at error correction level M, to need as few pieces as it can. Then it
uses the smallest version that holds a piece of that size, and the
highest level of error correction that this version allows, M at least.
One code that holds all the text does not move.

Version 10 is the largest because a smaller code lets the phone come
closer, so that each module is larger in the camera. Level M is the
lowest because a screen has glare, and a camera can see a code that is
half drawn.

Each module is two spaces side by side in one line, which is almost
square in most terminal fonts. Only the colours of the spaces make a
module light or dark. The codes need no UTF-8 and no special character
of the font, so every terminal shows them the same, also in tmux and on a
serial line. The codes are dark on light, with a quiet zone of two
modules. With colours, they are black on white. With no colours, they are
in reverse video, which is dark on light on a dark terminal.

The smallest code, version 1, needs a window of 83 columns and 28 lines.
A large text needs a larger code, because a stream has 255 pieces at
most. When no code fits, the screen gives the size of window that the
codes need.

## The order of the codes

The codes follow each other in order, five each second, and start again
after the last. `Space` stops them and starts them again. `Left` and
`Right` show the code before or after, and stop the codes.

A reader takes the pieces in any order. If it misses a code, it waits for
the code to come again.
