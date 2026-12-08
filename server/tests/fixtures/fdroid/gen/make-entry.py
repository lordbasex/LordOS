# make-entry.py <index-v2.json> <timestamp ms> — entry.json naming that index
import hashlib, json, os, sys
b = open(sys.argv[1], 'rb').read()
json.dump({"timestamp": int(sys.argv[2]), "version": 30000,
           "index": {"name": "/index-v2.json", "sha256": hashlib.sha256(b).hexdigest(), "size": len(b), "numPackages": 8},
           "diffs": {}}, sys.stdout)
