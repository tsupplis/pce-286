#!/usr/bin/env python3
"""Configured NPX BIOS/DOS smoke. Uses disposable images; needs testroms and images/dos.img."""
import argparse, hashlib, re, subprocess
from pathlib import Path
from test_at_native_boot import ROOT, prepare_native_image

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--emulator',type=Path,default=ROOT/'src/arch/ibmpc/pce-ibmpc')
    ap.add_argument('--output',type=Path,default=ROOT/'tests/memory-validation/npx-board-guest')
    machines=('xt','xt286','ibm','ami')
    ap.add_argument('--machine',choices=machines+('all',),default='all')
    args=ap.parse_args()
    original=hashlib.sha256((ROOT/'images/dos.img').read_bytes()).hexdigest()
    for machine in (machines if args.machine=='all' else (args.machine,)):
        xt=machine in ('xt','xt286')
        npx='8087' if machine=='xt' else '80287'
        defines=[] if xt else ['-DAT']
        if npx=='80287':
            defines.append('-DNPX287')
        out=args.output.resolve()/machine;out.mkdir(parents=True,exist_ok=True)
        payload=out/'tnpxboard.com'
        subprocess.run(['nasm','-f','bin',*defines,'-o',str(payload),'tests/asm/tnpxboard.asm'],cwd=ROOT,check=True)
        image,cfg=prepare_native_image(out,'npx',payload.read_bytes(),bios='ami' if machine=='ami' else 'ibm')
        if xt:
            text=(ROOT/'tests/test.cfg').read_text()
            if machine=='xt':
                text=text.replace('model = "80286"','model = "8088"')
            # Both XT variants use the same BIOS and NMI handler.
            text+='\ndisk { drive=0 type="auto" file="'+str(image)+'" readonly=1 }\n'
        else:
            text=cfg.read_text()
            if machine=='ami': text=re.sub(r'speed\s*=\s*2\b','speed = 24',text)
        cfg.write_text(text+'\nnpx { model="'+npx+'" }\n')
        with (out/'guest.log').open('w') as log:
            p=subprocess.run([str(args.emulator.resolve()),'-R','-c',str(cfg),'-t','null'],cwd=ROOT,stdout=log,stderr=subprocess.STDOUT,timeout=90)
        assert p.returncode==0,(machine,p.returncode,out/'guest.log')
        print('PASS',machine,'BIOS equipment / arithmetic / error handler / recovery',flush=True)
    assert hashlib.sha256((ROOT/'images/dos.img').read_bytes()).hexdigest()==original
if __name__=='__main__': main()
