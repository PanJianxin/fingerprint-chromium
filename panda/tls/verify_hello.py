#!/usr/bin/env python3
"""Inspect actual emitted ClientHello bytes; no JA hash equality assumptions."""
import json
import sys

def parse(raw):
    data = bytes.fromhex(raw.strip())
    assert data[0] == 22 and data[5] == 1
    p = 9 + 2 + 32
    p += 1 + data[p]
    size = int.from_bytes(data[p:p+2], 'big'); p += 2
    ciphers = [int.from_bytes(data[i:i+2], 'big') for i in range(p, p+size, 2)]
    p += size
    p += 1 + data[p]
    end = p + 2 + int.from_bytes(data[p:p+2], 'big'); p += 2
    extensions = {}
    while p < end:
        kind = int.from_bytes(data[p:p+2], 'big')
        size = int.from_bytes(data[p+2:p+4], 'big'); p += 4
        extensions[kind] = data[p:p+size]; p += size
    def pairs(kind):
        value = extensions.get(kind, b'\0\0')[2:]
        return [int.from_bytes(value[i:i+2], 'big') for i in range(0, len(value), 2)]
    value = extensions.get(16,b'\0\0')[2:]; alpn = []
    while value:
        alpn.append(value[1:1+value[0]].decode()); value=value[1+value[0]:]
    return {'ciphers':ciphers,'extensions':list(extensions),'groups':pairs(10),
            'signatures':pairs(13),'alpn':alpn}

lines = [parse(line) for line in sys.stdin if line.strip()]
assert len(lines)==3
native, first, second = lines
assert first == second, 'fixed custom fields changed between two handshakes'
assert first['alpn']==['http/1.1','h2']
assert first['groups']==[29,23]
assert first['signatures']==[0x0804,0x0403]
assert first['ciphers']==[0xc02f,0xc02b], first['ciphers']
assert all(value & 0x0f0f != 0x0a0a for value in first['extensions']+first['ciphers'])
assert 43 not in first['extensions'], 'TLS 1.3 still offered despite maxVersion=1.2'
assert native!=first
print(json.dumps({'componentHandshakePassed':True,'fixedFieldsStable':True,
                 'alpn':first['alpn'],'groups':first['groups'],
                 'signatureAlgorithms':first['signatures'],
                 'tls12CipherOrder':first['ciphers'],
                 'greaseDisabled':True,'tls13NotOffered':True},indent=2))
