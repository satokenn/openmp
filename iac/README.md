# 自宅 Proxmox で実験環境を用意する

PVE 9.2.2 の `pve` に Ubuntu Server 24.04 の VM を4台作り、GCC・OpenMP・Open MPI をセットアップする。VM は既存の Proxmox プール `terraform_lab` に作成する。構成と課題条件は [自宅実験環境の仕様書](../docs/home-lab-iac.md) を参照。

## 初回設定

操作端末に Terraform 1.10 以上、Ansible、Python 3、OpenSSH が必要。VM と同じ IPv4 LAN に接続する。DHCP アドレスの特定には、macOS で `route`・`arp`・`ping`、Linux で `ip`・`ping` を使う。

リポジトリのルートで設定ファイルを作る。

```bash
cp iac/terraform/home.tfvars.json.example iac/terraform/home.tfvars.json
```

- `vm_ids` に Proxmox で未使用の VM ID を4つ指定する。
- `memory_mib` と `disk_gib` に各 VM の容量を指定する。既存 VM の使用量と `local-lvm` の空きを確認する。
- `ssh_public_key` に操作端末の Ed25519 公開鍵を1行で入れる。対応する秘密鍵は操作端末の SSH 設定、SSH エージェント、または `ANSIBLE_PRIVATE_KEY_FILE` で指定する。
- `dhcp_subnet` に VM が DHCP でアドレスを取得する LAN の IPv4 サブネットを指定し、例の `192.0.2.0/24` を書き換える。Terraform が取得した各 VM の MAC アドレスを操作端末の ARP テーブルと照合して、利用時の IPv4 アドレスを特定する。実行起点は `openmp-lab-1`。

実行するシェルに `PROXMOX_VE_ENDPOINT`（`https://実際のホスト名:8006/`）と `PROXMOX_VE_API_TOKEN` を設定する。トークンには既存プール `/pool/terraform_lab` に対する `VM.Allocate` を含む VM 管理権限と、既存イメージ、ストレージ、ブリッジを使う権限が必要。TLS の証明書を信頼できる環境で実行する。証明書の検証を今回だけ省略する場合は、実行コマンドに `PROXMOX_VE_INSECURE=true` を付ける。 [プロバイダーの認証と権限](https://bpg.sh/docs/)

## コマンド

```bash
# VM の変更計画を表示し、yes を入力すると適用して Ansible の設定と確認を行う
./iac/lab setup --config iac/terraform/home.tfvars.json

# 稼働中の VM で OpenMP と MPI の動作確認を再実行
./iac/lab check
```

確認結果は `iac/results/` に保存する。OpenMP では8スレッドでの計算結果を確認する。MPI では8ランクで通信し、`1 VM × 8`、`2 VM × 4`、`4 VM × 2` の各配置で全ランクの実際のホスト名を照合する。

`setup` は既存 VM の削除・置換を含む計画を中止する。セットアップの途中から再実行する場合は、Terraform の状態を残して同じコマンドを使う。操作端末は VM の初回 SSH 接続でホスト鍵を記録し、次回以降は照合する。再作成で鍵が変わった場合は、Proxmox コンソールなどで新しい鍵を確認してから、該当する古い鍵を操作端末の `known_hosts` から外す。

## Terraform と Ansible を個別に実行する

リポジトリのルートから実行する。計画に意図した実験 VM の変更だけが含まれることを確認してから適用する。

```bash
terraform -chdir=iac/terraform init
terraform -chdir=iac/terraform validate
terraform -chdir=iac/terraform plan -var-file=home.tfvars.json -out=home.tfplan
terraform -chdir=iac/terraform show home.tfplan
terraform -chdir=iac/terraform apply home.tfplan
./iac/lab inventory > iac/ansible/inventory.json
ansible-playbook -i iac/ansible/inventory.json iac/ansible/setup.yml
ansible-playbook -i iac/ansible/inventory.json iac/ansible/check.yml
```

`setup.yml` に動作確認も含まれる。最後の `check.yml` は確認だけを再実行する場合に使う。

## 課題コードで性能を測定する

4台の VM が起動している状態で、リポジトリのルートから実行する。指定した Git コミットの課題コードを全 VM でビルドし、逐次版との比較と MPI のランク配置の確認に続けて本測定を行う。各実行のコマンド、出力、測定値と集計を指定先に保存する。測定中は同じ VM で別の実験を同時に実行しない。

```bash
ANSIBLE_PRIVATE_KEY_FILE="$HOME/.ssh/terraform-lab" ./iac/benchmark \
  --ref 95ce287 --matrix-size 1536 --jacobi-size 9216 --repetitions 5 \
  --results "iac/results/$(date -u +%Y%m%dT%H%M%SZ)-performance"
```

`--repetitions` は本測定の回数。ウォームアップ1回を別に実行する。実行の成否と出力は `commands.jsonl`、各回の測定値は `timings.jsonl`、中央値・速度向上・並列効率は `summary.json` に記録する。
