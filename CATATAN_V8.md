# Catatan debug Vigilante 8: 2nd Offense (30-12-2026)

## Masalah
Macet di layar "Checking for ... saved games". Tidak crash, tidak menggambar.

## Temuan (dari nrengine2.log)
- Game berputar di 801EC490..801EC4D8, menunggu event HwCARD (F0000011).
- Flag 801EDEF0..801EDEFC semuanya 0. Callback-nya di 801EBF80..801EBFBC.
- Flag SwCARD (F4000001) ada di 801EDEE0..801EDEEC.
- Pemanggil loop: 801EB000 (ra=801EB008).
- Operasi kartu terakhir di log: firstfile bu00:* -> none.

## Penyebab
Game menunggu event HwCARD sesudah firstfile, sedangkan engine tidak mengirimnya.

## Perbaikan (sudah dites, game bisa dimainkan)
Di src/psx/hle_bios.c, sesudah firstfile: kirim event F0000011, spec 0004 (ada kartu) atau 0100 (slot kosong).
Cadangan: hle_bios.c.bak. Status: BERHASIL (30-12-2026).

Source di PC: C:\v8. Jangan uninstall aplikasi kalau instal gagal (disc dan save hilang).
android_main.c masih berisi fix_cue (menurut serah terima lama, jangan dipakai).
