#!/usr/bin/env python3
"""Provision WPA2/WPA3-Personal Wi-Fi without putting credentials in command arguments."""
import argparse
import getpass
import hashlib
import os
import re
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("host", help="root@FOS-IP")
parser.add_argument("country", help="two-letter Wi-Fi regulatory country")
parser.add_argument("ssid")
args = parser.parse_args()

if not args.host.startswith("root@") or not re.fullmatch(r"[A-Z]{2}", args.country):
    parser.error("Use root@FOS-IP and a two-letter uppercase country code.")
ssid = args.ssid.encode("utf-8")
if not 1 <= len(ssid) <= 32:
    parser.error("The SSID must be 1–32 UTF-8 bytes.")

password = getpass.getpass("Wi-Fi passphrase: ")
if re.fullmatch(r"[0-9a-fA-F]{64}", password):
    psk = password.lower()
    sae = ""
else:
    raw = password.encode("utf-8")
    if not 8 <= len(raw) <= 63 or b"\x00" in raw:
        parser.error("Use an 8–63 byte WPA passphrase or a 64-character PSK.")
    psk = hashlib.pbkdf2_hmac("sha1", raw, ssid, 4096, 32).hex()
    sae = raw.hex()

command = ["ssh", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes"]
known_hosts = os.environ.get("FOS_KNOWN_HOSTS")
if known_hosts:
    command.extend(["-o", f"UserKnownHostsFile={known_hosts}"])
command.extend([args.host, "/usr/bin/fos-wifi configure"])
payload = f"{args.country}\n{ssid.hex()}\n{psk}\n{sae}\n"
subprocess.run(command, input=payload, text=True, check=True)
