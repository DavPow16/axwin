#!/bin/sh
# Test-sign a 64-bit driver image so Vista/7 x64 load it in test mode
# ("bcdedit /set testsigning on", or F8 -> Disable Driver Signature
# Enforcement). SHA-1 throughout: Vista x64's code integrity checks only
# SHA-1 signatures. The certificate is created once, outside the tree
# (AXW_CERT_DIR, default ~/.axwin-testcert); the .cer goes in the package
# so it can be added to the certificate stores.
#
# usage: tools/sign-test.sh driver.sys
set -e
img=$1
dir=${AXW_CERT_DIR:-$HOME/.axwin-testcert}
mkdir -p "$dir"
if [ ! -f "$dir/axwin-test.key" ]; then
	openssl req -x509 -newkey rsa:2048 -sha1 -nodes -days 7300 \
		-keyout "$dir/axwin-test.key" -out "$dir/axwin-test.pem" \
		-subj "/CN=axwin test signing (not trusted)/O=axwin project" \
		-addext "keyUsage=critical,digitalSignature" \
		-addext "extendedKeyUsage=codeSigning" 2>/dev/null
	openssl x509 -in "$dir/axwin-test.pem" -outform der -out "$dir/axwin-test.cer"
fi
osslsigncode sign -certs "$dir/axwin-test.pem" -key "$dir/axwin-test.key" -h sha1 \
	-n "axwin" -in "$img" -out "$img.signed" >/dev/null
mv "$img.signed" "$img"
osslsigncode verify -in "$img" 2>&1 | grep -E "Message digest algorithm|Signer's certificate|Subject:" | head -3 || true
