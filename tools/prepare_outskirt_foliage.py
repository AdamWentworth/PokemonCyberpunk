"""Author the Outskirt pilot from a prepared source catalog."""
import argparse
import json
from pathlib import Path
from asset_packages import sha
from vegetation_catalog import load_catalog

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args()
    config,inputs=load_catalog('cp2077-foliage-catalog-v1',args.out,'cp2077.foliage-catalog/v1')
    config.update(schema='cyberpunk-foliage-v1',placement=[17.2,0,-21.65],strength=.35,
                  texture_budget_bytes=6*1024*1024,recipe_sha256=sha(Path(__file__)),inputs=inputs)
    (args.out/'manifest.json').write_text(json.dumps(config,indent=2)+'\n')
    print('Authored foliage: '+str(args.out))

if __name__=='__main__':main()
