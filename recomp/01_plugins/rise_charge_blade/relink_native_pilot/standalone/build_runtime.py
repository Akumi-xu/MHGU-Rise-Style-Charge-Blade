from pathlib import Path
import os, shutil, subprocess, sys
from elftools.elf.elffile import ELFFile
here=Path(__file__).resolve().parent
project=here.parents[1]
root=project.parents[1]
sys.path.insert(0,str(project.parent))
from rise_shared_wire.scroll_tiles import write_tiles
from argparse import ArgumentParser
sys.path.insert(0,str(project))
from package_expansion import VERSION
from build_weapon_banks import require_inputs
parser=ArgumentParser()
parser.add_argument('run',type=Path)
parser.add_argument('src',type=Path)
parser.add_argument('--ndk',type=Path,help='Also build Android arm64-v8a')
parser.add_argument('--trace-refraction',action='store_true',help='Trace GU distortion programs in a local test build')
parser.add_argument('--trace-scene',action='store_true',help='Trace Charge Blade scene activity in an isolated Windows build')
parser.add_argument('--trace-fsm',action='store_true',help='Log local Charge Axe action ownership in a Windows test build')
parser.add_argument('--test-chord-loss',action='store_true',help='Drop the first weapon chord edge in a Windows FSM trace')
args=parser.parse_args()
if args.test_chord_loss and not args.trace_fsm:
    parser.error('Chord loss simulation is only available with --trace-fsm')
if (args.trace_refraction or args.trace_fsm or args.trace_scene) and args.ndk:
    parser.error('Use a separate Windows test build for diagnostics')
run,src=args.run.resolve(),args.src.resolve()
assert run.parent==root/'02_build/latest/runs' and (run/'.mhgu-task').is_file()
require_inputs(run)
mounts = (run/'headers/draw_mount_data.h').read_bytes()
if b'#define CB_ROLL_LINKS 3' not in mounts or b'#define CB_AXE_BOOST 479' not in mounts:
    parser.error('Prepare the roll exits and EX40 with build_roll_links.py first')
cc=os.environ.get("ARM_CC") or shutil.which("arm-none-eabi-gcc") or next((root / ".tools/arm-embedded-gcc").glob("*/bin/arm-none-eabi-gcc.exe"))
write_tiles((run/'headers/scroll_hud_data.h').read_text(encoding='utf8'),run/'headers/std_scroll_tiles.h')
elf=run/'logic.elf'
# Use the manifest version in the in-game startup message as well.
defines=[f'-DCB_RUNTIME_VERSION="{VERSION}"']
if args.trace_refraction: defines.append('-DCB_TRACE_REFRACTION')
if args.trace_fsm: defines.append('-DCB_TRACE_FSM')
if args.trace_scene: defines.append('-DCB_TRACE_SCENE')
if args.test_chord_loss: defines.append('-DCB_TEST_CHORD_LOSS')
subprocess.run([cc, *defines, *'-std=c11 -mcpu=cortex-a57 -marm -mfpu=neon -mfloat-abi=softfp -O2 -fPIC -ffreestanding -fno-builtin -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -fvisibility=hidden -nostdlib -shared -Wall -Wextra -Werror -DCB_RELINK_PILOT -DCB_RUNTIME_ONLY -Wl,-Bsymbolic,--build-id=none'.split(),'-I',run/'headers',project/'style.c','-o',elf],check=True)
with elf.open('rb') as f:
 e=ELFFile(f)
 segments=[s for s in e.iter_segments() if s['p_type']=='PT_LOAD']
 image=bytearray(max(s['p_vaddr']+s['p_memsz'] for s in segments))
 for s in segments:
    a=s['p_vaddr']
    image[a:a+s['p_filesz']]=s.data()
 syms=e.get_section_by_name('.dynsym')
 symbols={s.name:s['st_value'] for s in syms.iter_symbols()}
 rel=[]
 imports=[]
 for sec in e.iter_sections():
    if sec['sh_type']!='SHT_REL':continue
    for r in sec.iter_relocations():
        typ,off=r['r_info_type'],r['r_offset']
        assert off+4<=len(image) and off%4==0
        if typ==23:rel.append(off)
        else:
            assert typ==22
            name=syms.get_symbol(r['r_info_sym']).name
            assert name.isidentifier() and not name.startswith('forge_')
            imports.append((name,off))
 print('ARM image:',len(image),'bytes,',len(rel),'relocations,',len(imports),'local services')
 with (run/'logic.h').open('w') as h:
    for name in ['cb_relink_v1','cb_onInit','cb_onUpdate','cb_onImGuiRender','cb_onImGuiFreeRender']:
        print('#define ENTRY_'+name,symbols[name],file=h)
    print('static unsigned char image[%d] = '%len(image),file=h)
    raw=image.rstrip(b'\0')
    for i in range(0,len(raw),128): print('"'+''.join('\\x%02x'%x for x in raw[i:i+128])+'"',file=h)
    print(';\nstatic const uint32_t reloc[]={'+','.join(map(str,rel))+'};',file=h)
    print('enum { '+','.join('svc_'+n for n,_ in imports)+', svc_count };',file=h)
    print('static const uint32_t imports[]={'+','.join(str(i) for _,i in imports)+'};',file=h)
common=['-DCB_RUNTIME_ONLY','-shared','-O2','-Wall','-Werror','-I',src/'runtime','-I',run,here.parent/'combat.c']
if args.trace_scene:common.append('-DCB_TRACE_SCENE')
def plugin(folder,compiler,flags,library):
    out=folder/'runtime_mods/cb-combat'
    out.mkdir(parents=True,exist_ok=True)
    subprocess.run([compiler,*common,*flags,'-o',out/library],check=True)
    ini=(here.parent/'combat.ini').read_text(encoding='ascii')
    ini=ini.replace('version = 0.1.0','version = '+VERSION).replace('combat.dll',library)
    (out/'mod.ini').write_text(ini,encoding='ascii',newline='\n')
    # Only known private dependencies belong here, never a dump or source tree.
    folder=out/'efx'
    folder.mkdir(exist_ok=True)
    if folder.is_symlink() or folder.resolve().parent!=out.resolve():
        raise ValueError(folder)
    assets=[name+'.efx.2818730' for name in ('charge','flash','pin','guard','tether','burst','element')]
    for name in [*assets,'textures.rxa','pin.epvcolors','burst.epvcolors','weapon.cbe','ascendance.cbl']:
        source=run/'efx'/name
        dest=folder/name
        if source.resolve().parent!=run/'efx' or dest.is_symlink():
            raise ValueError(name)
        if dest.exists():
            if not dest.samefile(source):
                raise FileExistsError(f'Use a fresh work directory for changed EFX inputs: {dest}')
        else:
            os.link(source,dest)
    print(out/library)

plugin(run/'Windows' if args.ndk else run,shutil.which('clang') or r'C:\msys64\ucrt64\bin\clang.exe',[], 'combat.dll')
if args.ndk:
    clang=args.ndk/'toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe'
    plugin(run/'Android',clang,['--target=aarch64-linux-android29','-fPIC','-fvisibility=hidden',
        '-Wl,-z,defs,-z,relro,-z,now,-z,max-page-size=16384,-soname,libcb_combat.so',
        '-ldl','-lm'], 'libcb_combat.so')
else:
    (run/'runtime_mods/enabled.txt').write_text('cb-combat\n',encoding='ascii')
