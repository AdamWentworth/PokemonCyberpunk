"""Read only pinned, prepared source data; the game never imports a research module."""
import json
import shutil
from asset_packages import PROJECT, contained, read_lock, read_manifest, sha, transfer

def load_catalog(identity, output, schema):
    entry=next(e for e in read_lock() if e['id']==identity)
    root=contained(PROJECT,entry['target'])
    receipt=root/('publication-'+identity+'.json')
    transfer(entry,verify_only=receipt.exists())
    publication=read_manifest(receipt,entry)
    config=json.loads((root/'catalog.json').read_text())
    if config.get('schema')!=schema:raise ValueError('Unexpected foliage catalog schema')
    published={f['path']:f['sha256'] for f in publication['files']}
    for name,expected in config['files'].items():
        if published.get(name)!=expected:raise ValueError('Catalog file is not in pinned publication: '+name)
        contained(output,name)
    output.mkdir(parents=True,exist_ok=True)
    for name in config['files']:
        shutil.copyfile(contained(root,name),contained(output,name))
    return config,{str(receipt.resolve()):sha(receipt)}
