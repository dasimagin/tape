import subprocess
import sys

node, test, sdk = sys.argv[1:]
subprocess.run([node, test, sdk], check=True)
