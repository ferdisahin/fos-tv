FOS TV first boot

Ethernet uses DHCP automatically. The TV shell starts independently.
For Wi-Fi, place a private wpa_supplicant.conf in this directory.
It will be imported into the writable FOS data partition on the next boot.
Remove the credentials from this boot partition after setup.

Optional development access:
- development.enabled (empty file)
- authorized_keys (one Ed25519 public key)
- vnc.pass (private 8-byte VNC password file)
- admin_authorized_keys (optional single Ed25519 public key for system updates)
The image contains none of these credentials. SSH authentication is key-only. Administrator access is disabled unless
an explicit administrator public key is provisioned.
VNC listens on loopback only and requires an SSH tunnel.

The default display mode is auto. To force HDMI or headless development mode,
change fos.display=auto in cmdline.txt to fos.display=hdmi or fos.display=remote.
For local recovery and diagnostics, append fos.recovery=1 to cmdline.txt.
