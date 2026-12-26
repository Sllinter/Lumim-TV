"""Refresh the Homebrew Channel listing from the published Lumim TV IPK."""
from pathlib import Path
import json, subprocess, re, shutil

root = Path(__file__).resolve().parents[1]
site = root / 'webos'
repo = 'Sllinter/Lumim-TV'
base = 'https://raw.githubusercontent.com/' + repo + '/main/webos'
appid = 'io.github.sllinter.lumimtv'
version = (root / 'VERSION').read_text().strip()
release = json.loads(subprocess.check_output(['gh', 'api', f'repos/{repo}/releases/tags/v{version}']))
filename = f'{appid}_{version}_arm.ipk'
asset, = [a for a in release['assets'] if a['name'] == filename]
if not re.fullmatch('sha256:[0-9a-f]{64}', asset.get('digest') or ''):
    raise ValueError('Missing IPK SHA-256')
if release['draft'] or release['prerelease']:
    raise ValueError('Publish a stable release first')
manifest = dict(id=appid, version=version, type='native', title='Lumim TV',
                appDescription='TV ao vivo com favoritos e guia de programação. Use sua própria playlist ou addon.',
                iconUri=base+'/icon.png', sourceUrl='https://github.com/'+repo,
                rootRequired=False, ipkUrl=asset['browser_download_url'],
                ipkHash={'sha256':asset['digest'][7:]}, releaseNotes=release['body'])
listing = dict(paging=dict(page=1,count=1,maxPage=1,itemsTotal=1), packages=[
    dict(id=appid, title=manifest['title'], iconUri=manifest['iconUri'], pool='main',
         manifestUrl=base+'/manifest.json', shortDescription=manifest['appDescription'], manifest=manifest)])
site.mkdir(exist_ok=True)
shutil.copyfile(root/'packaging/webos/icon.png', site/'icon.png')
for name, obj in [('manifest',manifest), ('apps',listing)]:
    (site/(name+'.json')).write_text(json.dumps(obj, ensure_ascii=False, indent=2)+'\n', encoding='utf-8')
