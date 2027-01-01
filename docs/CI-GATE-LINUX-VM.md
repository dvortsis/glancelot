# Linux gate runner in a virtual machine

Written for: the repository owner, setting up a home server (Unraid in this example) so that the Linux part of the full gate runs there.

**What you get.** The Linux part (`docker build`) on a machine of its own, about an hour per gate.

**Why a virtual machine.** The repository is public, and whoever controls Docker controls the machine it runs on. A virtual machine of its own keeps the runner away from the server's files, shares and containers. Don't give the runner the server's own Docker, and don't mount any share in the virtual machine.

You need about 30 minutes, 8 CPU threads, 16 GB of memory and 100 GB of space on an SSD.

## 1. Download Ubuntu Server on the server

About 4.1 GB from Ubuntu's own site. Open the server's terminal (in Unraid: the `>_` icon at the top right) and go to the folder for installation images. If your share isn't called `isos`, change the first line.

```bash
cd /mnt/user/isos
wget https://releases.ubuntu.com/24.04/ubuntu-24.04.5-live-server-amd64.iso
echo "97f3d7ffb032c3eb3b23d2c8be9cc76e60c2c1f2c0146ba5ba9fe01cafae0fd8 *ubuntu-24.04.5-live-server-amd64.iso" | sha256sum --check
```

The last line must end in `OK`. If it doesn't, delete the file and download it again.

## 2. Create the virtual machine

In Unraid, open **VMs** and choose **Add VM**, then the Ubuntu or Linux template. If there is no VMs page, turn it on under *Settings → VM Manager*.

| Setting | Value |
|---|---|
| Name | `glancelot-linux-gate` |
| CPUs | 8 threads; leave the first core to the server |
| Initial and maximum memory | 16 GB |
| OS install ISO | the file from step 1 |
| Primary vDisk | 100 GB, VirtIO, on an SSD pool |
| Unraid share | leave empty |
| Network | the default bridge |
| Autostart | on |

Start it and open its screen with **VNC Remote**.

## 3. Install Ubuntu

Keep the suggested answers, except for these:

- **Storage:** use the entire disk, and **clear "Set up this disk as an LVM group"**. With it, Ubuntu leaves part of the disk unused.
- **Profile:** any user name and a password of your own. You need the password in step 4.
- **OpenSSH server:** install it. The lead starts targeted test runs over it.
- **Featured snaps:** none. Docker comes in the next step.

At the end choose **Reboot Now**. If it asks you to remove the installation medium, press Enter.

### Keep it away from the home network

The gate runs code from a public repository, so the virtual machine needs the internet and nothing at home. Set this up on the server, outside the virtual machine, so that nothing inside can undo it:

- Block what the virtual machine sends to the home network, the server included. Leave only name lookup (DNS) and address assignment (DHCP) at the router.
- Turn IPv6 off for it, or block it in the same way.
- Connections that you open to the virtual machine, such as SSH, still work. Reach a port that Docker opens in it through an SSH tunnel.

Check it from inside the virtual machine, now and after each restart of the server: a request to the server or another device at home must time out, and `curl -I https://github.com` must answer.

## 4. Install Docker in the virtual machine

Sign in and run:

```bash
sudo apt-get update
sudo apt-get install -y docker.io docker-buildx git python3
sudo usermod -aG docker "$USER"
sudo reboot
```

Sign in again and check that Docker answers without `sudo`:

```bash
docker info --format '{{.ServerVersion}}, {{.NCPU}} CPUs'
```

## 5. Connect it to GitHub

1. In GitHub, open the repository's *Settings → Actions → Runners → New self-hosted runner* and choose **Linux** and **x64**.
2. In the virtual machine, run the commands under **Download** on that page, the hash check included.
3. Don't use the page's `config.sh` line. Use this one, with the token that the page shows. The token is a secret and expires after an hour: paste it only here.

   ```bash
   ./config.sh --url https://github.com/dvortsis/glancelot --token <token from that page> \
     --name glancelot-linux-gate --labels glancelot-gate-linux --work _work --unattended
   ```

4. Start it as a service, so that it also runs after a restart:

   ```bash
   sudo ./svc.sh install "$USER"
   sudo ./svc.sh start
   ```

The *Runners* page now lists `glancelot-linux-gate` as **Idle**. That is all you have to do; the lead does the rest.

## 6. Try it (the lead)

Start the Linux part alone on a branch: `gh workflow run windows-gate.yml --ref <branch> -f part=linux -f docker=always`.

A Linux job that stays **queued** means that the virtual machine is off or its service isn't running. A gate can also run in two halves on the same commit, first `part=linux`, then `part=windows`, when the two machines aren't on at the same time.

## Upkeep

- The job limits Docker's build cache, so the disk doesn't fill up.
- Ubuntu installs its security updates by itself. Restart the virtual machine now and then, when no gate is running.
- To remove it: remove the runner on GitHub's *Runners* page, then delete the virtual machine.
