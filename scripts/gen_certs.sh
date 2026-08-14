#!/bin/bash
#
# Generate the certificate chain used by libtetrissh.
#
# Creates a self-signed CA, then a server certificate signed by that CA. The client bundles the CA
# certificate and verifies the server against it during the handshake, so the server can prove its
# identity without any TLS library.
#
# Usage: ./scripts/gen_certs.sh [extra-ip-or-hostname ...]
#
# Any extra arguments are added to the server certificate as Subject Alternative Names. This matters
# for LAN play: clients connect by IP, so the server IP must appear in the SAN list.

set -euo pipefail


# ===== CONFIGURATION =====

CERT_DIR="certs"
KEY_BITS=2048
DAYS_CA=3650
DAYS_SERVER=825


# ===== HELPERS =====

# Collect every non-loopback IPv4 address on this host so the server certificate is valid for
# whichever interface a client happens to reach us on.
detect_local_ips() {

    ip -4 -o addr show scope global 2>/dev/null | awk '{split($4, a, "/"); print a[1]}'

}


# ===== SUBJECT ALTERNATIVE NAMES =====

# always valid for local testing
SAN_ENTRIES="DNS:localhost,IP:127.0.0.1"

# add every detected LAN address
for ip in $(detect_local_ips); do

    SAN_ENTRIES="${SAN_ENTRIES},IP:${ip}"

done

# add any caller-supplied addresses, guessing IP vs DNS by leading digit
for extra in "$@"; do

    if [[ "$extra" =~ ^[0-9] ]]; then

        SAN_ENTRIES="${SAN_ENTRIES},IP:${extra}"

    else

        SAN_ENTRIES="${SAN_ENTRIES},DNS:${extra}"

    fi

done


# ===== GENERATION =====

mkdir -p "$CERT_DIR"

echo "[*] subject alternative names: ${SAN_ENTRIES}"

# certificate authority key and self-signed certificate
echo "[*] generating certificate authority"
openssl req -x509 -newkey "rsa:${KEY_BITS}" -nodes \
    -keyout "${CERT_DIR}/ca.key" \
    -out "${CERT_DIR}/ca.crt" \
    -days "$DAYS_CA" \
    -subj "/C=SG/O=tetriSH/CN=tetriSH Root CA" \
    2>/dev/null

# server key and certificate signing request
echo "[*] generating server key and request"
openssl req -newkey "rsa:${KEY_BITS}" -nodes \
    -keyout "${CERT_DIR}/server.key" \
    -out "${CERT_DIR}/server.csr" \
    -subj "/C=SG/O=tetriSH/CN=tetrisd" \
    2>/dev/null

# sign the server certificate with the certificate authority
echo "[*] signing server certificate"
openssl x509 -req \
    -in "${CERT_DIR}/server.csr" \
    -CA "${CERT_DIR}/ca.crt" \
    -CAkey "${CERT_DIR}/ca.key" \
    -CAcreateserial \
    -out "${CERT_DIR}/server.crt" \
    -days "$DAYS_SERVER" \
    -extfile <(printf "subjectAltName=%s\nbasicConstraints=CA:FALSE\nkeyUsage=digitalSignature,keyEncipherment\n" "$SAN_ENTRIES") \
    2>/dev/null

# private keys must not be world readable
chmod 600 "${CERT_DIR}/ca.key" "${CERT_DIR}/server.key"

# request is only an intermediate artefact
rm -f "${CERT_DIR}/server.csr"


# ===== VERIFICATION =====

# prove the chain validates before anything tries to use it at runtime
echo "[*] verifying chain"
openssl verify -CAfile "${CERT_DIR}/ca.crt" "${CERT_DIR}/server.crt"

echo "[+] certificates written to ${CERT_DIR}/"
