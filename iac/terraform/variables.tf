variable "vm_ids" {
  type     = list(number)
  nullable = false
  validation {
    condition     = length(var.vm_ids) == 4 && length(distinct(var.vm_ids)) == 4 && alltrue([for id in var.vm_ids : id >= 100 && id <= 999999999 && floor(id) == id])
    error_message = "未使用で重複しない VM ID（100〜999999999 の整数）を4つ指定してください。"
  }
}

variable "memory_mib" {
  type     = number
  nullable = false
  validation {
    condition     = var.memory_mib > 0 && floor(var.memory_mib) == var.memory_mib
    error_message = "各 VM のメモリ容量を正の整数（MiB）で指定してください。"
  }
}

variable "disk_gib" {
  type     = number
  nullable = false
  validation {
    condition     = var.disk_gib > 0 && floor(var.disk_gib) == var.disk_gib
    error_message = "各 VM のディスク容量を正の整数（GiB）で指定してください。"
  }
}

variable "ssh_public_key" {
  type     = string
  nullable = false
  validation {
    condition     = can(regex("^ssh-ed25519 [A-Za-z0-9+/=]+( [^\r\n]*)?$", trimspace(var.ssh_public_key)))
    error_message = "操作端末の Ed25519 SSH 公開鍵を1行で指定してください。"
  }
}

variable "dhcp_subnet" {
  type     = string
  nullable = false
  validation {
    condition = try(
      can(cidrnetmask(var.dhcp_subnet)) &&
      cidrhost(var.dhcp_subnet, 0) == split("/", var.dhcp_subnet)[0] &&
      tonumber(split("/", var.dhcp_subnet)[1]) >= 24 &&
      tonumber(split("/", var.dhcp_subnet)[1]) <= 29,
      false
    )
    error_message = "操作端末と VM が共用する IPv4 サブネット（/24〜/29）を指定してください。"
  }
}
