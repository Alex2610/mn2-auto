/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026-2027 Alex2610. Part of Android Auto for MediaNav, see NOTICE.md. No warranty */
/* lang.h: every text exists twice, and the language is chosen while the program runs: the installer asks for it, and for English it leaves the file english.on next to the programs.
 * The main file of a program defines LANG_HERE before it includes this. -DAA_ENGLISH: English, when nothing was chosen */
#ifndef AA_LANG_H
#define AA_LANG_H
#ifndef LANG_HERE
extern int in_english;
#elif defined AA_ENGLISH
int in_english = 1;
#else
int in_english;
#endif
#define TR(it, en) (in_english ? (en) : (it))
#endif
