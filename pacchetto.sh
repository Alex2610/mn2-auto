#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Builds everything and puts the files for the stick into pacchetto/ and a zip. aa_cert.pem and aa_key.pem are never in it.
set -euo pipefail
cd "$(dirname "$0")"; ./build.sh aadrv aa_run cpdrv cp_run mn2_boot mn2_button >/dev/null
rm -rf pacchetto mn2_auto.zip; mkdir pacchetto
cp build/{aadrv.dll,aa_run.exe,cpdrv.dll,cp_run.exe,mn2_boot.exe,mn2_button.exe} pacchetto/
cp build/mn2_button.exe pacchetto/ULC2_recovery.exe; cp build/mn2_button.exe pacchetto/mn2_rimuovi.exe; cp build/mn2_button.exe pacchetto/mn2_remove.exe
cp docs/INSTALLAZIONE.it.md pacchetto/LEGGIMI.md; cp docs/INSTALL.md pacchetto/README.md; sed -i '/^\*\[/,+1d' pacchetto/LEGGIMI.md pacchetto/README.md; cp LICENSE pacchetto/LICENSE.txt
(cd pacchetto && md5sum * > ../build/md5.txt); python3 -I -c "import shutil; shutil.make_archive('mn2_auto', 'zip', 'pacchetto')"; cat build/md5.txt
