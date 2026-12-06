# OpenMP・MPI 演習

講義「分散処理並列計算論」の課題に取り組むリポジトリです。行列積とヤコビ法を OpenMP・MPI で並列化し、逐次版との比較で正しさを確認します。各課題に応じて、実行時間やプロセスごとのメモリ使用量を調べます。

- [課題要件](docs/homework.md) に、課題1〜5の実装内容、実験条件、レポートに記載する項目をまとめています。
- [自宅 Proxmox の実行手順](iac/README.md) に、実験用 VM の構築と OpenMP・MPI の動作確認コマンドを記載しています。
- [実装方針](AGENTS.md) に、講義資料のサンプルコードを基に実装と検証を進める際のルールをまとめています。

## 課題別のソースコード

各課題は、入力の生成、並列計算、逐次版との比較を1本の C ファイルにまとめています。

| 課題 | 内容 | ソースファイル |
| --- | --- | --- |
| 1 | OpenMP による行列積 | [task1_matmul_omp.c](src/task1_matmul_omp.c) |
| 2 | MPI による行列積 | [task2_matmul_mpi.c](src/task2_matmul_mpi.c) |
| 3 | B のブロックを巡回させる MPI 行列積 | [task3_matmul_mpi_ring.c](src/task3_matmul_mpi_ring.c) |
| 4 | OpenMP によるヤコビ法 | [task4_jacobi_omp.c](src/task4_jacobi_omp.c) |
| 5 | MPI によるヤコビ法 | [task5_jacobi_mpi.c](src/task5_jacobi_mpi.c) |

ビルドと実行の手順は、[課題1〜3](docs/matmul.md)と[課題4・5](docs/jacobi.md)を参照してください。

## ディレクトリ構成
| パス | 用途 |
| --- | --- |
| `docs/` | 課題要件と実験に関する文書 |
| `iac/` | 実験用 VM の構成管理 |
| `iac/terraform/` | 実験用 VM を用意するための Terraform 設定 |
| `iac/ansible/` | VM に実験環境をセットアップするための Ansible 設定 |
| `src/` | 課題ごとの C プログラム |
