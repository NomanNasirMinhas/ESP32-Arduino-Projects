"""Run only against the companion in-memory fixture. Never opens a USB device."""
import hashlib
import os
import subprocess
import sys
from fido2.hid import CAPABILITY, CTAPHID
from fido2.ctap import CtapError
from fido2.ctap2 import Ctap2, ClientPin


class Simulator:
    capabilities = CAPABILITY.CBOR
    approve = True

    def __init__(self, exe):
        self.proc = subprocess.Popen([exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)

    def call(self, cmd, payload, *args):
        assert cmd == CTAPHID.CBOR
        self.proc.stdin.write(("+" if self.approve else "-") + payload.hex() + "\n")
        self.proc.stdin.flush()
        result = self.proc.stdout.readline()
        if not result:
            raise RuntimeError("fixture stopped")
        return bytes.fromhex(result)


def expect(code, operation):
    try:
        operation()
    except CtapError as e:
        assert e.code == code, (code, e.code)
    else:
        raise AssertionError(f"expected error {code}")


def test(dev):
    ctap = Ctap2(dev)
    assert ctap.info.versions == ["FIDO_2_0"]
    assert not ctap.info.options["clientPin"] and ctap.info.options["rk"]
    assert str(ctap.info.aaguid) == "397a21ea-2c36-4b53-8fc2-ab96728eb709"
    assert dev.call(CTAPHID.CBOR, bytes.fromhex("01a201000101")) == b"\x12"
    print("PASS canonical CBOR, GetInfo, duplicate-key rejection")

    pin = ClientPin(ctap)
    value = os.urandom(8).hex()
    dev.approve = False
    expect(0x2f, lambda: pin.set_pin(value))
    assert not ctap.get_info().options["clientPin"]
    dev.approve = True
    pin.set_pin(value)
    assert ctap.get_info().options["clientPin"]
    assert pin.get_pin_retries()[0] == 8
    token = pin.get_pin_token(value)
    print("PASS PIN setup, confirmation, ECDH and PIN token")

    rp = {"id": "nano.example", "name": "Nano test"}
    user = {"id": os.urandom(16), "name": "Local demo"}
    algs = [{"type": "public-key", "alg": -7}]

    def auth(digest):
        return dict(pin_uv_param=pin.protocol.authenticate(token, digest), pin_uv_protocol=1)

    def register(digest, **kw):
        return ctap.make_credential(digest, rp, user, algs, options={"rk": True}, **auth(digest), **kw)

    d = os.urandom(32)
    expect(0x36, lambda: ctap.make_credential(d, rp, user, algs))
    dev.approve = False
    expect(0x2f, lambda: register(d))
    dev.approve = True
    att = register(d)
    key = att.auth_data.credential_data
    assert att.fmt == "packed" and att.auth_data.flags == 0x45
    assert att.auth_data.rp_id_hash == hashlib.sha256(rp["id"].encode()).digest()
    key.public_key.verify(att.auth_data + d, att.att_stmt["sig"])
    allow = [{"id": key.credential_id, "type": "public-key"}]
    expect(0x19, lambda: register(os.urandom(32), exclude_list=allow))
    print("PASS PIN and touch required, ES256 registration, attestation and duplicate exclusion")

    d = os.urandom(32)
    expect(0x2e, lambda: ctap.get_assertion("other.example", d, allow, **auth(d)))
    dev.approve = False
    expect(0x2f, lambda: ctap.get_assertion(rp["id"], d, allow, **auth(d)))
    dev.approve = True
    a = ctap.get_assertion(rp["id"], d, allow, **auth(d))
    assert a.auth_data.flags == 5 and a.user["id"] == user["id"]
    key.public_key.verify(a.auth_data + d, a.signature)
    print("PASS RP isolation, button gate and independent assertion verification")

    new_value = os.urandom(9).hex()
    pin.change_pin(value, new_value)
    token = pin.get_pin_token(new_value)
    d = os.urandom(32)
    b = ctap.get_assertion(rp["id"], d, **auth(d))
    assert b.auth_data.counter > a.auth_data.counter and b.credential["id"] == key.credential_id
    key.public_key.verify(b.auth_data + d, b.signature)
    print("PASS PIN change preserves discoverable credential and counter")
    user["id"] = os.urandom(16)
    register(os.urandom(32))
    d = os.urandom(32)
    first = ctap.get_assertion(rp["id"], d, **auth(d))
    assert first.number_of_credentials == 2
    second = ctap.get_next_assertion()
    assert second.credential["id"] != first.credential["id"]
    expect(0x30, ctap.get_next_assertion)
    print("PASS multiple accounts and next-assertion lifetime")

    assert "hmac-secret" in ctap.info.extensions
    user["id"] = os.urandom(16)
    fresh = register(os.urandom(32), extensions={"hmac-secret": True})
    assert fresh.auth_data.extensions == {"hmac-secret": True}
    hkey = fresh.auth_data.credential_data
    ids = [{"id": hkey.credential_id, "type": "public-key"}]

    def secret(salts, bad=False, legacy=False):
        digest = os.urandom(32)
        peer, shared = pin._get_shared_secret()
        enc = pin.protocol.encrypt(shared, salts)
        mac = pin.protocol.authenticate(shared, enc)
        ext = {"hmac-secret": {1: peer, 2: enc, 3: bytes(16) if bad else mac, 4: 1}}
        response = ctap.get_assertion(rp["id"], digest, allow if legacy else ids, ext, **auth(digest))
        k = key if legacy else hkey
        k.public_key.verify(response.auth_data + digest, response.signature)
        if legacy:
            assert not response.auth_data.extensions
            return
        return pin.protocol.decrypt(shared, response.auth_data.extensions["hmac-secret"])

    salt, salt2 = os.urandom(32), os.urandom(32)
    secret(salt, legacy=True)
    dev.approve = False
    expect(0x2f, lambda: secret(salt))
    dev.approve = True
    expect(0x33, lambda: secret(salt, bad=True))
    one, two = secret(salt), secret(salt2)
    assert one != two and len(one) == 32 and secret(salt + salt2) == one + two
    next_pin = os.urandom(8).hex()
    pin.change_pin(new_value, next_pin)
    token = pin.get_pin_token(next_pin)
    assert secret(salt) == one
    print("PASS signed hmac-secret, salt authentication, physical confirmation, legacy slot and PIN change")


if __name__ == "__main__":
    simulator = Simulator(sys.argv[1])
    try:
        test(simulator)
    finally:
        simulator.proc.stdin.close()
        simulator.proc.wait(timeout=3)
