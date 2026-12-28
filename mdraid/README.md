# Linux の MD RAID を NetBSD の dm で読み書きする target の試験

ここに在るのは試験に使う写しで、開発は別の場所でしている。Linux の code は使っていない。

- `src/` superblock、配置、RAID1 と RAID5 の書き込み。OS に依らない部分
- `netbsd/` dm の target と、member を見て table を作る `mdassemble`
- `tests/` host での試験、壊した superblock を作る `hostile.c`、Linux と交互に使う `round/`
- `tests/vectors/` mdadm で作った小さな array と superblock
- `ci/` GitHub Actions で走らせる script。`ci/plan` を変えて push すると、そこに書いた試験が走る

RAID5 は、動作中に member が一つ落ちても書き続ける。始めから member が足りない時は読み取り専用になる。
