"""One foreground native-map match per invocation. See build_portable_bench.py."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
import zipfile

import perf_pure as pp
import perf_lab as pl

KIT = Path(sys.executable).resolve().parent.parent if getattr(sys, 'frozen', False) else Path.cwd()
MAP = 'mc_pure_dense.map'
BASE = 'MapsMO/Challenge/c_madness.map'


def machine():
    script = r"""
    $ErrorActionPreference='Stop'
    [Console]::OutputEncoding=[Text.Encoding]::UTF8
    @{cpu=@(Get-CimInstance Win32_Processor | Select-Object Name,NumberOfCores,NumberOfLogicalProcessors)
      gpu=@(Get-CimInstance Win32_VideoController | Select-Object Name,DriverVersion)
      ramGB=[math]::Round((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory/1GB,1)
      os=(Get-CimInstance Win32_OperatingSystem).Version} | ConvertTo-Json -Depth 4 -Compress
    """
    try:
        return json.loads(subprocess.check_output(['powershell.exe','-NoProfile','-Command',script],
                                                   timeout=25, stderr=subprocess.DEVNULL))
    except (OSError, ValueError, subprocess.SubprocessError):
        print('未取得硬件型号，仍会保留帧时间。')
        return {'hardware': 'unknown'}


def require(ok, msg):
    if not ok:
        raise ValueError(msg)


def game_path(arg):
    f = KIT / 'game-path.txt'
    if not arg and f.is_file():
        arg = f.read_text(encoding='utf-8').strip()
    if not arg:
        arg = input('请将心灵终结游戏目录拖到窗口，按回车确认\n').strip().strip('"')
    require(arg, '未选择游戏目录')
    game = Path(arg).resolve()
    if game.is_file():
        game = game.parent
    require(game != KIT and game not in KIT.parents and KIT not in game.parents,
            '请将测试工具解压到游戏目录之外，例如 D:\\MOTest')
    for name in ('gamemd.exe','RA2MO.ini','ddraw.ini','Ares.dll','cncnet5.dll','cncnet5mo.dll',BASE):
        require((game/name).is_file(), '游戏目录缺少 '+name+'。请检查目录并先正常启动游戏一次。')
    return game


def prepare(game, temp, setup):
    bundle = KIT/'MO-Hextech.zip'
    require(pl.sha256_file(bundle)==setup['package'], '测试包不匹配，请重新完整解压。')
    require(pl.sha256_file(game/'gamemd.exe')==setup['game'], '游戏版本不兼容，未启动。')
    text=(game/BASE).read_text(encoding='latin1')
    require(hashlib.sha256(text.encode('latin1')).hexdigest()==setup['base'], '挑战地图版本不同，未启动。')
    lines=text.split('\n')
    for i,j,patch in reversed(setup['changes']):
        lines[i:j]=patch
    core=temp/'core'
    core.mkdir()
    with zipfile.ZipFile(bundle) as z:
        for name in ('HEXCore.syx','MOExperience.syx','HEXCore.ini','HEXCore.mix','MOExperience.ini',
                     'MOExperienceResources/en-US.ini','MOExperienceResources/zh-CN.ini','SyringeEx.exe'):
            dest=core/name.replace('.syx','.dll')
            dest.parent.mkdir(exist_ok=True)
            dest.write_bytes(z.read(name))
        for name in z.namelist():
            if re.fullmatch(r'MO-Hextech/Audio/[\w.-]+\.wav',name):
                z.extract(name,core)
    pl.ROOT=pp.ROOT=temp
    ini=temp/'third_party/moee/dist/MOExperience.ini'
    ini.parent.mkdir(parents=True)
    shutil.copyfile(core/'MOExperience.ini',ini)
    pl.DEFAULT_GAME,pl.DEFAULT_LAB,pl.DEFAULT_RUNS=game,temp/'lab',temp/'raw'
    lab=pl.ensure_lab(game,pl.DEFAULT_LAB)
    shutil.copyfile(core/'SyringeEx.exe',lab/'SyringeEx.exe')
    pp.build_dense_map('\n'.join(lines),lab/MAP)
    require(pl.sha256_file(lab/MAP)==setup['map'], '地图生成校验失败')
    return core


def summarize(d, mode, setup, hw, game):
    require(d['stop_reason']=='reached-frame-995' and d['map_sha']==setup['map'],
            '未正常到达第 995 帧，本次不计分。')
    expected=['Ares.dll','cncnet5.dll','cncnet5mo.dll']
    if mode!='pure':
        expected += ['MOExperience.syx','HEXCore.syx']
        hx=d.get('hx') or {}
        logs=' '.join(hx.get('fastblit_lines',[])+hx.get('voxel_lines',[]))
        require(not hx.get('disabled') and not hx.get('debug_exception') and not hx.get('has_fail_or_crash')
                and (('FastBlit session=off VoxelRuns=off' in logs and 'active=1' not in logs)
                     if mode=='renderOff' else
                     all(x in logs for x in ('self=PASS','active=1','indexed PASS','shadow PASS'))),
                '绘制优化未通过校验，本次不计分。')
    require(sorted(d['loaded_dlls'])==sorted(expected),'加载组件不符合测试组要求。')
    snap=d['snapshots']['575']
    require(snap['near_battle_center']>500,'战区单位过少，检查地图版本。')
    ini=(game/'RA2MO.ini').read_text(encoding='latin1')
    settings=dict(re.findall(r'(?im)^(ScreenWidth|ScreenHeight|Video\.Windowed)\s*=\s*([^\s;]+)',ini))
    # Limit collection to display configuration. Do not send paths or the INI.
    ddraw=(game/'ddraw.ini').read_text(encoding='latin1')
    main_section=re.split(r'(?m)^\s*\[',ddraw,maxsplit=2)
    display=dict(re.findall(r'(?im)^(renderer|windowed|fullscreen|maxfps|vsync|singlecpu|maxgameticks|width|height)\s*=\s*([a-z0-9_.-]+)',main_section[1] if len(main_section)>1 else ddraw))
    config=dict(hw=hw,video=settings,map=d['map_sha'],package=setup['package'],
                protocol=2,ddraw=display,camera575=snap['tactical_pos'],
                files={n:pl.sha256_file(game/n) for n in ('gamemd.exe','ddraw.ini','Ares.dll','cncnet5.dll','cncnet5mo.dll','ddraw.dll') if (game/n).is_file()})
    return dict(config=config,mode=mode,modules=d['loaded_dlls'],hashes=d['injected_hashes'],
                near575=snap['near_battle_center'],camera575=snap['tactical_pos'],
                near_by_frame={k:v['near_battle_center'] for k,v in d['snapshots'].items()},
                sampling=d['sampling'],render=(d.get('moe') or {}).get('dense'),
                alignment_ms=(d.get('moe') or {}).get('align_rmse_ms'),
                battle=d['phase_180_960'],dense=d['phase_560_800'],seeds=d['init_seeds'])


def report(results, data, raw):
    stamp=time.strftime('%Y%m%d-%H%M%S')+'-'+data['mode']
    group=hashlib.sha256(json.dumps(data['config'],sort_keys=True).encode()).hexdigest()[:12]
    folder=results/group
    folder.mkdir(parents=True,exist_ok=True)
    target=folder/(stamp+'.json')
    stamps=dict(json.loads((raw/'frame_times.json').read_text()))
    require(all(i in stamps for i in range(560,801)), '密战采样缺帧，本局不计分。')
    data['dense_ms']=[round((stamps[i+1]-stamps[i])/1e6,4) for i in range(560,800)]
    target.write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding='utf8')
    totals={'pure':[],'optimized':[],'renderOff':[]}
    with (folder/'summary.csv').open('w',encoding='utf-8-sig',newline='') as f:
        w=csv.writer(f)
        w.writerow(['记录','战斗逻辑帧每秒','密战逻辑帧每秒','P95毫秒','P99毫秒','超100毫秒百分比','最低完整秒窗','战区单位575','地图ms','帧间隔ms','采样进程CPU秒'])
        for p in sorted(folder.glob('*.json')):
            r=json.loads(p.read_text(encoding='utf8'))
            t=r['dense']
            totals[r['mode']].append(t['fps'])
            w.writerow([p.stem,r['battle']['fps'],t['fps'],t['p95_ms'],t['p99_ms'],t['gt100_pct'],t['complete_1s_min_fps'],r['near575'],
                        (r['render'] or {}).get('mapPass_ms'),(r['render'] or {}).get('frameGap_ms'),
                        r['sampling'].get('cpu_s')])
    msg=f"本局密战 {data['dense']['fps']:.2f} 逻辑帧/秒，P95 {data['dense']['p95_ms']:.1f} ms"
    for ref,label in [('pure','纯净版'),('renderOff','同插件关闭绘制优化')]:
        if totals[ref] and totals['optimized']:
            a=statistics.median(totals[ref])
            b=statistics.median(totals['optimized'])
            msg+=f"\n{label} {a:.3f}（{len(totals[ref])} 局），优化版 {b:.3f}（{len(totals['optimized'])} 局），中位数差异 {(b/a-1)*100:+.1f}%"
    if not all(totals.values()):
        msg+='\n同配置尚缺 '+', '.join(k for k,v in totals.items() if not v)
    (folder/'comparison.txt').write_text(msg,encoding='utf-8-sig')
    with zipfile.ZipFile(results/(group+'.zip'),'w',zipfile.ZIP_DEFLATED) as z:
        for path in folder.iterdir():
            if path.is_file() and path.suffix in ('.json','.txt','.csv'):
                z.write(path,path.name)
    print(msg, '\n请回传', results/(group+'.zip'))


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('mode',choices=('pure','optimized','renderOff'))
    ap.add_argument('game',nargs='?')
    ap.add_argument('--check',action='store_true')
    a=ap.parse_args()
    game=game_path(a.game)
    require(not pl.running_procs(),'请先关闭游戏和客户端。')
    setup=json.loads((KIT/'runner/setup.json').read_text(encoding='utf8'))
    print('正在准备独立测试目录，首次复制需要一些时间。')
    hw=machine()
    with tempfile.TemporaryDirectory(prefix='hx-',dir=KIT) as tmp:
        core=prepare(game,Path(tmp),setup)
        if a.check:
            print('环境与地图校验通过，未启动游戏。')
            return
        (KIT/'game-path.txt').write_text(str(game),encoding='utf8')
        print('即将前台运行一局，到第 995 帧自动退出。请勿切换窗口或操作单位。',flush=True)
        flags={'HEX_FAST_BLIT':'0','HEX_VXL_RUNS':'0'} if a.mode=='renderOff' else None
        d=pp.run_pure_map(a.mode,MAP,timeout_s=480,mode='pure' if a.mode=='pure' else 'plugin',
                          poll_ms=1,extra_env=flags,
                          core_dir=core,moee_dll=core/'MOExperience.dll',hex_perf=False)
        raw=pl.DEFAULT_RUNS/a.mode
        report(KIT/'Results',summarize(d,a.mode,setup,hw,game),raw)


if __name__=='__main__':
    try:
        main()
    except Exception as e:
        print('未完成测试。',e,'\n目录选错时请删除工具旁的 game-path.txt 再试。')
        sys.exit(1)
