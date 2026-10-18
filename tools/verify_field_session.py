"""Native controller focus/reconnect, item use, party order and encounter handoff."""
from project_renderers import APIS, REFERENCE_API
import argparse,json
from pathlib import Path

def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('root',type=Path)
 p.add_argument('--apis',nargs='+',default=APIS);p.add_argument('--aspects',nargs='+',default=['16x9','21x9'])
 p.add_argument('--hosts',nargs='+',default=['runtime','editor']);a=p.parse_args();rows=[]
 for phase in ['battle','returned']:
  for aspect in a.aspects:
   for api in a.apis:
    for host in a.hosts:
     path=a.root/phase/f'{aspect}-resolving-{api}-{host}.json';d=json.loads(path.read_text())
     assert d['mode']==('battle' if phase=='battle' else 'overworld'),(path,d['mode'])
     assert d['encounter_count']==1,(path,'encounter count')
     field=d['exploration']['field_menu'];party=field['party']
     assert [x['name'] for x in party]==['Espeon','Umbreon'],(path,'party order')
     assert [x['hp'] for x in party]==[78,70] and field['potion_count']==1,(path,'healing state',party,field['potion_count'])
     assert all(x['held_item']=='' for x in party),(path,'unexpected held item')
     if phase=='battle':
      rules=d['battle']['rules'];assert [x['name'] for x in rules['party'][:2]]==['Espeon','Umbreon'],path
      assert [x['hp'] for x in rules['party'][:2]]==[78,70] and rules['potion_count']==1,path
      actors=d['battle']['actors'][:2]
      assert [x['display_name'] for x in actors]==['Espeon','Umbreon'],(path,'model identity')
      assert [x['animation'] for x in actors]==['GC_Espeon_Idle','GC_Umbreon_Idle'],(path,'animation identity')
      assert [x['slot'] for x in actors]==['ally-left','ally-right'],(path,'slot identity')
      assert [x['position'] for x in actors]==[[-3.5,0.,-2.625],[-3.5,0.,2.625]],(path,'placement')
     else:
      assert field['screen']=='party' and d['last_outcome']=='aborted',(path,field['screen'],d['last_outcome'])
      assert d['exploration']['input']['selected'],(path,'controller not recovered')
     rows.append(dict(phase=phase,aspect=aspect,api=api,host=host,passed=True))
 (a.root/'qualification.json').write_text(json.dumps(dict(passed=True,cases=rows),indent=2)+'\n')
 print(f'PASS {len(rows)} controller/field-battle state cases')
if __name__=='__main__':main()
