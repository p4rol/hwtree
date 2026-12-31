# Writing

The rules for the text people read: the README, the manual, the help of the
screen and the messages. They are taken from ASD-STE100 (Simplified
Technical English): its writing rules, not its dictionary. In place of the
dictionary, hwtree has the glossary below. `tests/test_docs.sh` holds the
text to the rules, as [Checks](#checks) says.

## Where the rules apply

| Rule                                   | README | Manual | Help and messages |
|----------------------------------------|--------|--------|-------------------|
| One word, one meaning                  | yes    | yes    | yes               |
| One instruction per step, as a command | yes    | yes    |                   |
| Steps of at most 20 words              | yes    |        |                   |
| Sentences of at most 25 words          | yes    | yes    | yes               |
| At most three nouns in a row           | yes    | yes    | yes               |

The descriptions in `hwtree.fish`, which fish shows beside each
completion, count as help. The manual has no numbered steps, and it has
at most 1500 words of prose. The guide, `hwtree-dmesg.7`, has the rules of
the manual and at most 2000 words of prose. Its examples are lines of the
boot messages of `tests/cases/desktop`, and its hwtree commands run on
that case. It says what hwtree does and how to use it; how
the code works is in [development.md](development.md). The rules do not
apply to the documents in `docs/`, code comments, identifiers or test
names, where precision comes first.

## The rules

- **One word, one meaning.** Each term in the [glossary](#glossary) has one
  meaning, and each meaning has one term. A new term goes into the glossary
  in the same change. A word that was given up goes into
  [Retired words](#retired-words).
- **Steps.** A numbered step gives one instruction, as a command ("Run
  `make`."), in at most 20 words. A condition comes first ("If the folder
  is there, ...").
- **Sentences.** A sentence has at most 25 words. Split at "and", "so" or ";"
  when the parts are separate facts.
- **Nouns.** At most three nouns in a row.
- **Voice.** Say who does what: "hwtree reads the boot messages", not "the
  boot messages are read".
- **Spelling.** UK spelling in everything people read. Names that cannot
  change, such as `NO_COLOR` or `hw.sensors`, stay as they are.

## Glossary

| Term             | Meaning |
|------------------|---------|
| device           | What the kernel attached, or found with no driver, such as `em0`. |
| driver           | The part of the kernel that runs a device: `em` for `em0`. |
| parent           | The device that a device is attached at: `pci0` for `em0`. |
| child            | A device attached at another device. |
| tree             | The devices, each under its parent, from `mainbus0` down. |
| row              | One line of the tree: one device, or devices put together. |
| run              | Devices of one driver with the next numbers on one row: `cpu0–3`. |
| no driver        | A device that the boot messages call "not configured". |
| block            | A box of the blocks view: CPU, Memory, Storage, Network, USB or Other. |
| screen           | The full-screen view of `-i`. |
| tab              | One of the five parts of the screen: Tree, Blocks, Drivers, Interrupts or QR. |
| QR code          | A square of dark and light modules that a phone camera reads. The QR tab shows the boot messages as QR codes. |
| details          | The right side of the screen: the facts of the selected device. |
| source           | A thing hwtree reads, such as the boot messages or the sensors. |
| boot messages    | What the kernel printed at boot: `/var/run/dmesg.boot`. |
| manual           | A manual page, such as `azalia(4)`, which says what a driver is. |
| link             | The name of a manual in the text of a manual, such as `audio(4)`. `Enter` opens it. |
| pager            | The program that `man(1)` shows a manual in, one page at a time: `less(1)`. |
| message buffer   | What `dmesg(8)` prints: the boot messages and the lines after boot. |
| snapshot         | A folder with a text file for each source, made with `-S`. |
| private value    | A value that can identify the machine or tell where it is. hwtree shows `(hidden)` in its place. |
| completion       | A word that the fish shell offers when you press Tab: an option, a folder or a device. |

## Retired words

Matched without regard to case, in the README, the manual, the guide,
the code's string literals and the descriptions in `hwtree.fish`.
Comments, identifiers and the documents in `docs/` may keep them.

| Retired          | Use             | Why                                            |
|------------------|-----------------|------------------------------------------------|
| `node`           | device          | The code's word; people see devices.           |
| `dump`           | snapshot        | A dump is also a backup made by dump(8).       |
| `unconfigured`   | no driver       | The kernel's word, as one word, is not plain.  |
| `sensitive`      | private         | One word for the values that hwtree hides.     |

## Checks

`tests/test_docs.sh`, which `make test` runs, checks that:

- the README's sentences have at most 25 words, and its numbered steps are
  one sentence of at most 20 words (`tests/sentence_check.awk`, given the
  README's prose by `tests/md_prose.awk`);
- the manual's sentences have at most 25 words, and its prose has
  at most 1500 words (`tests/sentence_check.awk`, given the prose of the manual as
  `mandoc` shows it by `tests/man_prose.awk`);
- the guide's sentences have at most 25 words, and its prose has at most
  2000 words; each line of its examples is a line of
  `tests/cases/desktop/dmesg.boot`, and each of its hwtree commands runs on
  that case;
- the help of the screen has sentences of at most 25 words;
- the retired words above stay out of the README, the manual, the guide,
  the code's string literals and the descriptions in `hwtree.fish`;
- every option of the program is in the manual and in the README, and every
  key of the screen's help is in the manual and in the README;
- the files the README and these documents name exist, and their links work;
- the README, the manual, the help and `hwtree.fish` use UK spelling;
- the limits in this document are the limits the check uses.
