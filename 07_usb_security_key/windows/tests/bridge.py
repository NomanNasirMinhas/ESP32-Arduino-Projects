"""Connect the actual Windows FIDO client to a RAM-only build of Authenticator.cpp."""
import subprocess
import sys
from pathlib import Path
from fido2.ctap2 import Ctap2, ClientPin
from fido2.hid import CTAPHID
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tests"))
from interop import Simulator

sim = Simulator(sys.argv[1])
try:
    ClientPin(Ctap2(sim)).set_pin("Simulated-07")
    with subprocess.Popen([sys.argv[2]], text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as p:
        for line in p.stdout:
            reply = sim.call(CTAPHID.CBOR, bytes.fromhex(line.strip()))
            p.stdin.write(reply.hex() + "\n")
            p.stdin.flush()
        sys.exit(p.wait(timeout=3))
finally:
    sim.proc.stdin.close()
    sim.proc.wait(timeout=3)
