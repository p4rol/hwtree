# Security

## Reporting a vulnerability

Please report a vulnerability privately: on GitHub, open the repository's
Security tab and choose "Report a vulnerability". Do not open a public
issue for it. Say which version you used (`hwtree -V`), what you did, and
what happened.

## Supported versions

Only the latest release gets security fixes.

## What hwtree can do

hwtree is a C program for OpenBSD, and it is not setuid. It only reads:
it writes nothing but the files of a snapshot, in a new folder, with `-S`.
It opens no network connection.

- hwtree reads every source first, with unveil(2) limiting it to
  `/var/run/dmesg.boot`, `/dev` and `/usr/share/man/man4`, read-only. Then it calls pledge(2) with
  `stdio` only, or `stdio wpath cpath` for `-S`, which can write only in
  the folder of `-S`.
- The screen runs with `stdio tty`. A child process reads the sources
  again, with the same unveil(2) and no pledge(2), because pledge stops
  the sysctl(2) calls that read the message buffer and the hw values.
- For a manual on the screen, that child runs `/usr/bin/man`, which its
  unveil(2) allows to run. The name of the manual must be letters, digits
  and `_.+-`. The screen gets only the text.
- Without `-p`, hwtree hides the values that can identify the machine.
  The rules go by the form of each value, so look at a snapshot before
  you give it to other people.
