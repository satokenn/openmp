terraform {
  required_version = ">= 1.10"
  required_providers {
    proxmox = {
      source  = "bpg/proxmox"
      version = "0.125.0"
    }
  }
}

provider "proxmox" {}

locals {
  vm_names = ["openmp-lab-1", "openmp-lab-2", "openmp-lab-3", "openmp-lab-4"]
}

data "proxmox_file" "ubuntu" {
  content_type = "import"
  datastore_id = "local"
  node_name    = "pve"
  file_name    = "noble-server-cloudimg-amd64.qcow2"
}

resource "proxmox_virtual_environment_vm" "lab" {
  for_each   = toset(local.vm_names)
  name       = each.key
  node_name  = "pve"
  pool_id    = "terraform_lab"
  vm_id      = var.vm_ids[index(local.vm_names, each.key)]
  started    = true
  boot_order = ["virtio0"]

  cpu {
    cores = 8
    type  = "host"
  }

  memory {
    dedicated = var.memory_mib
    floating  = 0
  }

  disk {
    datastore_id = "local-lvm"
    import_from  = data.proxmox_file.ubuntu.id
    interface    = "virtio0"
    size         = var.disk_gib
  }

  network_device {
    bridge = "vmbr0"
  }

  initialization {
    datastore_id = "local-lvm"

    ip_config {
      ipv4 {
        address = "dhcp"
      }
    }

    user_account {
      username = "ubuntu"
      keys     = [var.ssh_public_key]
    }
  }
}

output "dhcp_inventory" {
  description = "Ansible の DHCP アドレス特定に使う接続情報"
  value = {
    subnet   = var.dhcp_subnet
    launcher = local.vm_names[0]
    mac_addresses = {
      for name, vm in proxmox_virtual_environment_vm.lab : name => vm.network_device[0].mac_address
    }
  }
}
