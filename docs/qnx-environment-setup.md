# QNX OS 8.0 Environment Setup Guide (Windows + WSL2 + QEMU)

This guide covers setting up a complete QNX OS 8.0 development and target environment on a Windows host using **WSL2 (Ubuntu 24.04)**, **QNX SDP 8.0**, **QEMU with KVM**, and **QNX `llama.cpp` (`llama-server`)**.

> **Note:** QNX supports Windows hosts natively, but WSL2 + Ubuntu is recommended because cross-compiling, CMake workflows, and open-source porting are significantly smoother on Linux.

---

## Architecture

```text
Windows Host / IDE
  └── WSL2 (Ubuntu 24.04 + QNX SDP 8.0: qcc / cmake / unpack_qemu_image.sh)
        └── ssh / scp (-i ~/.ssh/qnx-target -P 2222) ──▶ QNX OS 8.0 VM (QEMU x86_64 + KVM + llama-server :8080)
```

---

## Step 0: System Requirements

- Windows 10 (recent build) or Windows 11
- Hardware virtualization enabled in BIOS/UEFI (Intel VT-x or AMD-V)
- ~30 GB free disk space
- 16 GB RAM recommended (8 GB is tight when running QEMU with 8 GB allocated)

---

## Step 1: Obtain a QNX SDP 8.0 License

1. Open the **QNX Everywhere** portal on [qnx.com](https://www.qnx.com/) and create a **myQNX** account.
2. Request the **non-commercial QNX SDP 8.0 license**; a license key will be sent to your email.
3. Log in at `qnx.com` and download **QNX Software Center for Linux hosts** (a `.run` installer).

---

## Step 2: Install WSL2 + Ubuntu 24.04 & Enable Nested KVM

In **PowerShell (Administrator)**:

```powershell
wsl --install -d Ubuntu-24.04
```

Reboot if prompted, create your Linux user, and verify that WSL2 is active (`VERSION 2`):

```powershell
wsl -l -v
```

Enable nested virtualization on Windows 11/WSL2 so `/dev/kvm` is exposed inside Ubuntu (`%UserProfile%\.wslconfig`):

```ini
[wsl2]
nestedVirtualization=true
```

Apply by running `wsl --shutdown` in PowerShell, then reopen Ubuntu.

---

## Step 3: Install QNX Software Center (inside Ubuntu)

Copy the downloaded `.run` installer from your Windows `Downloads` folder into your Linux home directory and run it:

```bash
cd "$HOME"
cp /mnt/c/Users/<windows-user>/Downloads/qnx-setup-<version>-linux.run .
chmod +x qnx-setup-<version>-linux.run
./qnx-setup-<version>-linux.run
```

Accept the license agreement. The default installation path is `$HOME/qnx/qnxsoftwarecenter`.

---

## Step 4: Install QNX SDP 8.0

Install QNX SDP 8.0 (`qnx800`) into `~/qnx800` using the QNX Software Center CLI:

```bash
export USER_NAME="your-myqnx-username"
export PASSWORD="your-myqnx-password"
export LICENSE_KEY="your-license-key"

~/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt \
  -myqnx.user "$USER_NAME" \
  -myqnx.password "$PASSWORD" \
  -cleanInstall \
  -mirrorBaseline qnx800 \
  -installBaseline com.qnx.qnx800 \
  -destination ~/qnx800
```

> **Optional (GUI):** The GUI installer also works under WSLg if you install `sudo apt install -y default-jre libswt-gtk-4-java`.

---

## Step 5: Verify the Toolchain

Source the SDP environment script and invoke `qcc`:

```bash
source ~/qnx800/qnxsdp-env.sh
qcc
```

Expected output:

```text
cc: no files to process
```

You must run `source ~/qnx800/qnxsdp-env.sh` in every new shell session, or append it to `~/.bashrc` so it loads automatically.

---

## Step 6: Install QEMU and KVM Dependencies

Inside Ubuntu:

```bash
sudo apt update
sudo apt install -y qemu-system-x86 bridge-utils net-tools openssh-client curl
sudo usermod -aG kvm "$USER"
```

*(Optional — only needed if using `mkqnximage --run` with `virbr0` networking: `sudo apt install -y libvirt-clients libvirt-daemon-system`, enable `systemd=true` in `/etc/wsl.conf`, and join group `libvirt`.)*

Restart your WSL2 terminal so the `kvm` group membership takes effect and verify `/dev/kvm` exists (`ls -l /dev/kvm`).

> **ARM64 (`aarch64le`) targets:** Also install `qemu-system-arm`.

---

## Step 7: Unpack, Build, and Run the QNX 8.0 QEMU Image (`run-qsti-8g-fast.sh`)

We use the **QNX Software Target Image (QSTI)** for `x86_64`, unpacked from `~/qnx800/images/qemu` and booted with a dedicated launcher script (`run-qsti-8g-fast.sh`).

### 7.1 First-Time Image Unpack & Launcher Script Creation

1. Source the SDP environment and unpack the QSTI image:

   ```bash
   source ~/qnx800/qnxsdp-env.sh
   cd ~/qnx800/images/qemu
   ./unpack_qemu_image.sh
   ```

   This generates the bootable kernel image (`output/ifs.bin`) and virtual disk (`output/disk-qemu.vmdk`) inside `~/qnx800/images/qemu/qemu`.

2. Enter the unpacked directory and create `run-qsti-8g-fast.sh`:

   ```bash
   cd ~/qnx800/images/qemu/qemu

   cat << 'EOF' > run-qsti-8g-fast.sh
   #!/usr/bin/env bash
   qemu-system-x86_64 \
     -smp 6,sockets=1,cores=6,threads=1 \
     --enable-kvm \
     --cpu host,host-phys-bits-limit=39 \
     -m 8G \
     -drive file=output/disk-qemu.vmdk,if=ide,id=drv0,cache=writeback,aio=threads \
     -netdev user,id=net0,hostfwd=tcp::2222-:22,hostfwd=tcp::8080-:8080 \
     -device virtio-net-pci,netdev=net0,mac=52:54:00:cf:bf:ed \
     -pidfile output/qemu.pid \
     -kernel output/ifs.bin \
     -serial mon:stdio \
     -object rng-random,filename=/dev/urandom,id=rng0 \
     -device virtio-rng-pci,rng=rng0 \
     -vga none \
     -device virtio-vga-gl \
     -display sdl,gl=on
   EOF

   chmod +x run-qsti-8g-fast.sh
   ```

   *(Tip: Replace `-vga none -device virtio-vga-gl -display sdl,gl=on` with `-nographic` when running headless over SSH/WSL2 without a GUI window.)*

### 7.2 Booting and Managing the Image Every Time

Use `run-qsti-8g-fast.sh` every time you start the QNX 8.0 QEMU target:

```bash
cd ~/qnx800/images/qemu/qemu
./run-qsti-8g-fast.sh
```

- **Networking & SSH:** `hostfwd=tcp::2222-:22` forwards local port `2222` on WSL2/Windows to SSH port `22` on the QNX VM, and `hostfwd=tcp::8080-:8080` forwards port `8080`.
- **Persistent disk:** Installed `apk` packages and `/data/home/qnxuser/models` persist in `output/disk-qemu.vmdk` across reboots.
- **Stopping the VM:** Run `shutdown` inside the QNX shell, or terminate the QEMU process using `output/qemu.pid`.
- **Rebuilding / resetting the image:** Re-run `./unpack_qemu_image.sh` in `~/qnx800/images/qemu` (resets `output/disk-qemu.vmdk`), then boot again with `./run-qsti-8g-fast.sh`.

---

## Step 8: Configure Passwordless SSH & Run Hello World

On the QSTI QEMU image, the default SSH user is `qnxuser` on port `2222`.

1. **Generate and install an SSH key once (from WSL2 Ubuntu):**

   ```bash
   ssh-keygen -t ed25519 -f ~/.ssh/qnx-target -N ""
   ssh-copy-id -i ~/.ssh/qnx-target.pub -p 2222 qnxuser@127.0.0.1
   ```

2. **Verify passwordless SSH & cross-compile Hello World:**

   ```bash
   source ~/qnx800/qnxsdp-env.sh
   ssh -i ~/.ssh/qnx-target -p 2222 qnxuser@127.0.0.1 "uname -a && pidin info"

   cat > hello.c <<'EOF'
   #include <stdio.h>
   int main(void) {
       puts("Hello from QNX 8.0!");
       return 0;
   }
   EOF

   qcc -Vgcc_ntox86_64 hello.c -o hello        # use -Vgcc_ntoaarch64le for ARM64
   scp -i ~/.ssh/qnx-target -P 2222 hello qnxuser@127.0.0.1:/tmp/
   ssh -i ~/.ssh/qnx-target -p 2222 qnxuser@127.0.0.1 "/tmp/hello"
   ```

---

## Step 9: QNX `llama.cpp` APK, Model Staging & `llama-server --jinja`

1. **Install the official QNX `llama.cpp` packages inside the QNX VM** *(QSTI uses `apk`; use `pkgin install llama.cpp` if your custom image uses `pkgin`)*:

   ```sh
   cat /etc/apk/repositories
   sudo apk update
   apk search llama
   sudo apk add llama.cpp llama.cpp-libs llama.cpp-extras llama-server
   which llama-server
   ```

   *(Note: `qnx-agent-runtime` uses a self-contained C++17 risk scorer in `decided`, so no `onnxruntime` APK is required unless you also configure `security.decision_endpoint`.)*

2. **Download a GGUF model in WSL2 and copy it to `/data/home/qnxuser/models/`:**

   ```bash
   mkdir -p ~/models && cd ~/models
   # Fast CPU-verified tool-calling fallback (used in Demo):
   curl -L -O https://huggingface.co/bartowski/Qwen2.5-1.5B-Instruct-GGUF/resolve/main/Qwen2.5-1.5B-Instruct-Q4_K_M.gguf
   # Optional Qwen3.5 2B model:
   # curl -L -O https://huggingface.co/unsloth/Qwen3.5-2B-GGUF/resolve/main/Qwen3.5-2B-UD-Q4_K_XL.gguf

   ssh -i ~/.ssh/qnx-target -p 2222 qnxuser@127.0.0.1 "mkdir -p /data/home/qnxuser/models"
   scp -i ~/.ssh/qnx-target -P 2222 ~/models/Qwen2.5-1.5B-Instruct-Q4_K_M.gguf qnxuser@127.0.0.1:/data/home/qnxuser/models/
   ```

3. **Start `llama-server` on `:8080` with `--jinja` enabled for tool calling:**

   ```sh
   # On QNX VM:
   export OPENBLAS_NUM_THREADS=1
   export OMP_NUM_THREADS=4
   export OMP_STACKSIZE=512K

   slay -f llama-server 2>/dev/null || true
   nohup llama-server \
     -m /data/home/qnxuser/models/Qwen2.5-1.5B-Instruct-Q4_K_M.gguf \
     --jinja -ngl 0 --no-mmap --cache-ram 0 -c 4096 -t 4 \
     --host 127.0.0.1 --port 8080 \
     </dev/null >/tmp/llama.log 2>&1 &

   sleep 8 && curl -sS http://127.0.0.1:8080/health
   # Expected: {"status":"ok"}
   ```

   - **`--jinja` is required** so `llama-server` parses OpenAI `tools` definitions and emits structured `tool_calls` instead of plain text.
   - If running `Qwen3.5-2B-UD-Q4_K_XL.gguf` (or Qwen3), add `--chat-template-kwargs '{"enable_thinking":false}'` so reasoning blocks do not exhaust `max_tokens`.

   > **Important ABI Note:** QNX's `llama.cpp` APK is built with Clang 21 and ships without C++ headers for SDP `q++` (`libstdc++`). `agentd` communicates with `llama-server` strictly over localhost HTTP (`/v1/chat/completions`), keeping trust zones and C++ runtimes cleanly isolated.

---

## Troubleshooting

- **No `/dev/kvm` in WSL2:** Add `nestedVirtualization=true` under `[wsl2]` in `%UserProfile%\.wslconfig`, run `wsl --shutdown` in PowerShell, and confirm hardware virtualization is enabled in BIOS/UEFI. Without `/dev/kvm`, QEMU falls back to slow software TCG emulation.
- **Tool call arrives as plain text:** Confirm `llama-server` was started with `--jinja`.
- **Permission denied on `/dev/kvm`:** Confirm your user is in the `kvm` group (`groups`) and restart the WSL2 terminal after `sudo usermod -aG kvm "$USER"`.
- **Slow builds:** Keep repositories, `~/qnx800`, and build directories inside the WSL2 Linux filesystem (`~/`), not under `/mnt/c/`.
- **QEMU display window:** Wait until QNX Screen has finished starting before maximizing or resizing the QEMU window (or use `-nographic`).
