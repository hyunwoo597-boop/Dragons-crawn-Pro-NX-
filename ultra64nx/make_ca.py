# 믿을 인증 기관 목록(ca.pem) 만들기: 리눅스의 모질라 목록에서 GitHub가 쓰거나 쓸 만한 곳만 고른다. 사용: make_ca.py /etc/ssl/certs/ca-certificates.crt > ca.pem
import re, subprocess, sys
WANT = ['DigiCert Global Root CA', 'DigiCert Global Root G2', 'DigiCert Global Root G3', 'DigiCert High Assurance EV Root CA', 'DigiCert Trusted Root G4', 'DigiCert TLS RSA4096 Root G5', 'DigiCert TLS ECC P384 Root G5', 'USERTrust RSA Certification Authority', 'USERTrust ECC Certification Authority', 'COMODO RSA Certification Authority', 'Sectigo Public Server Authentication Root R46', 'Sectigo Public Server Authentication Root E46', 'ISRG Root X1', 'ISRG Root X2', 'GTS Root R1', 'GTS Root R2', 'GTS Root R3', 'GTS Root R4', 'GlobalSign', 'GlobalSign Root CA', 'Amazon Root CA 1']
got = {}
for p in re.findall(r'-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----', open(sys.argv[1]).read(), re.S):
    s = subprocess.run(['openssl', 'x509', '-noout', '-subject', '-nameopt', 'multiline', '-checkend', '31536000'], input=p, capture_output=True, text=True); m = re.search(r'commonName\s*= (.*)', s.stdout)
    if m and m[1] in WANT and s.returncode == 0: got[m[1] + p[30:60]] = p
print('\n'.join(got.values())); print('없음:', [w for w in WANT if not any(k.startswith(w) for k in got)], len(got), file=sys.stderr)
