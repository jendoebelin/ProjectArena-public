"""The Project Arena Facebook Page: an announcement from tools/discord/posts.json posted there too.
  preview:  python -I tools/discord/facebook_post.py preview "TITLE"   (prints the text as the Page would show it; sends nothing)
  post:     python -I tools/discord/facebook_post.py post "TITLE"      (posts it, with its picture; the owner approves first)
  check:    python -I tools/discord/facebook_post.py check             (the token's page, permissions and expiry; sends nothing)
  reel:     python -I tools/discord/facebook_post.py reel VIDEO.mp4 "CAPTION"   (a vertical video, 3-90 s, as a Reel;
            the owner approves the clip and caption first)
  comments: python -I tools/discord/facebook_post.py comments [DAYS]   (the Page's posts' comments of the last DAYS days,
            default 7, newest first, with each comment's ID; reads only; needs pages_read_user_content)
  reply:    python -I tools/discord/facebook_post.py reply COMMENT_ID "TEXT"   (a reply as the Page; the owner approves
            the exact text first; needs pages_manage_engagement)
The Page token: facebook.local.cfg in the project root (gitignored): page_id=..., token=... (a Page token from an
extended login: it doesn't expire, though Meta wants the login confirmed again every 90 days). Never print the token,
never commit it. Facebook shows no markdown: Discord's **bold** is taken out, the title goes on top."""
import json
import os
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
POSTS = os.path.join(ROOT, 'tools', 'discord', 'posts.json')
PICS = os.path.join(ROOT, 'build', 'discord_draft')
CFG = os.path.join(ROOT, 'facebook.local.cfg')
API = 'https://graph.facebook.com/v21.0/'


def load_cfg():
    cfg = {}
    for ln in open(CFG, encoding='utf-8-sig'):
        ln = ln.strip()
        if '=' in ln and not ln.startswith('#'):
            k, v = ln.split('=', 1)
            cfg[k.strip()] = v.strip().strip('"')
    return cfg['page_id'], cfg['token']


def call(token, path, params=None, data=None, files=None):
    url = API + path + ('?' + urllib.parse.urlencode(params) if params else '')
    headers = {'Authorization': 'Bearer ' + token}
    body = None
    if files:
        b = uuid.uuid4().hex
        parts = []
        for k, v in (data or {}).items():
            parts.append(('--%s\r\nContent-Disposition: form-data; name="%s"\r\n\r\n%s\r\n' % (b, k, v)).encode('utf-8'))
        for k, (name, raw, kind) in files.items():
            parts.append(('--%s\r\nContent-Disposition: form-data; name="%s"; filename="%s"\r\nContent-Type: %s\r\n\r\n'
                          % (b, k, name, kind)).encode('utf-8') + raw + b'\r\n')
        body = b''.join(parts) + ('--%s--\r\n' % b).encode('utf-8')
        headers['Content-Type'] = 'multipart/form-data; boundary=' + b
    elif data is not None:
        body = urllib.parse.urlencode(data).encode('utf-8')
        headers['Content-Type'] = 'application/x-www-form-urlencoded'
    req = urllib.request.Request(url, data=body, headers=headers, method='POST' if body is not None else 'GET')
    try:
        return json.load(urllib.request.urlopen(req, timeout=120))
    except urllib.error.HTTPError as e:
        return json.load(e)


def find(title):
    for p in json.load(open(POSTS, encoding='utf-8')):
        if p['title'] == title:
            return p
    sys.exit('no post titled %r in posts.json' % title)


def fb_text(p):
    """the Page's text: the title, then the post without markdown"""
    t = re.sub(r'\*\*(.+?)\*\*', r'\1', p['text'])
    t = re.sub(r'__(.+?)__', r'\1', t)
    return p['title'] + '\n\n' + t


def reel(video, caption):
    """a Reel: start an upload, send the file, publish it (Meta's Reels publishing API)"""
    pid, tok = load_cfg()
    raw = open(video, 'rb').read()
    start = call(tok, pid + '/video_reels', data={'upload_phase': 'start'})
    if 'video_id' not in start:
        sys.exit('Facebook said: %s' % start.get('error', {}).get('message', start))
    vid = start['video_id']
    req = urllib.request.Request(start.get('upload_url') or 'https://rupload.facebook.com/video-upload/v21.0/' + vid, data=raw,
                                 headers={'Authorization': 'OAuth ' + tok, 'offset': '0', 'file_size': str(len(raw))}, method='POST')
    try:
        up = json.load(urllib.request.urlopen(req, timeout=600))
    except urllib.error.HTTPError as e:
        up = json.load(e)
    if not up.get('success'):
        sys.exit('the upload failed: %s' % up)
    fin = call(tok, pid + '/video_reels', data={'upload_phase': 'finish', 'video_id': vid, 'video_state': 'PUBLISHED',
                                                 'description': caption})
    if not fin.get('success'):
        sys.exit('Facebook said: %s' % fin.get('error', {}).get('message', fin))
    print('the Reel is processing; it shows on the Page in a few minutes: video %s' % vid)


def comments(days):
    """every comment on the Page's posts of the last `days` days (and their replies), newest first"""
    pid, tok = load_cfg()
    since = int(time.time() - days * 86400)
    posts = call(tok, pid + '/published_posts', {'fields': 'id,message,created_time', 'limit': 50})
    if 'error' in posts:
        sys.exit('Facebook said: %s' % posts['error'].get('message'))
    rows = []
    for p in posts.get('data', []):
        r = call(tok, p['id'] + '/comments', {'fields': 'id,message,created_time,from,comment_count',
                                                'filter': 'stream', 'order': 'reverse_chronological', 'limit': 100})
        if 'error' in r:
            sys.exit('Facebook said: %s' % r['error'].get('message'))
        for c in r.get('data', []):
            t = time.mktime(time.strptime(c['created_time'][:19], '%Y-%m-%dT%H:%M:%S'))
            if t >= since:
                who = 'the Page' if c.get('from', {}).get('id') == pid else 'a visitor'
                rows.append((c['created_time'], c['id'], who, (p.get('message') or '').split('\n')[0][:50], c.get('message', '')))
    for when, cid, who, post, msg in sorted(rows, reverse=True):
        print('%s  %s  (%s, on "%s")\n    %s' % (when[:16].replace('T', ' '), cid, who, post, msg.replace('\n', '\n    ')))
    print('%d comments in the last %d days' % (len(rows), days))


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ('preview', 'post', 'check', 'reel', 'comments', 'reply'):
        sys.exit(__doc__)
    if sys.argv[1] == 'reel':
        if len(sys.argv) < 4:
            sys.exit('reel VIDEO.mp4 "CAPTION"')
        return reel(sys.argv[2], sys.argv[3])
    if sys.argv[1] == 'comments':
        return comments(float(sys.argv[2]) if len(sys.argv) > 2 else 7)
    if sys.argv[1] == 'reply':
        if len(sys.argv) < 4:
            sys.exit('reply COMMENT_ID "TEXT"')
        pid, tok = load_cfg()
        r = call(tok, sys.argv[2] + '/comments', data={'message': sys.argv[3]})
        if 'error' in r:
            sys.exit('Facebook said: %s' % r['error'].get('message'))
        print('replied: %s' % r.get('id'))
        return
    if sys.argv[1] == 'check':
        pid, tok = load_cfg()
        d = call(tok, 'debug_token', {'input_token': tok}).get('data', {})
        exp = d.get('data_access_expires_at')
        print('page token: %s, valid: %s, for this page: %s, expires: %s' % (
            d.get('type') == 'PAGE', d.get('is_valid'), str(d.get('profile_id')) == pid, 'never' if d.get('expires_at') == 0 else d.get('expires_at')))
        if exp:
            days = (exp - time.time()) / 86400
            print('data access confirmed until %s (%.0f days)%s' % (time.strftime('%Y-%m-%d', time.localtime(exp)), days,
                                                                  ': make a new token soon' if days < 14 else ''))
        print('permissions:', ', '.join(d.get('scopes', [])))
        return
    title = sys.argv[2] if len(sys.argv) > 2 else sys.exit('which post? give its title')
    p = find(title)
    text = fb_text(p)
    if sys.argv[1] == 'preview':
        print(text)
        print('\n[picture: %s]' % p['image'] if p.get('image') else '\n[no picture]')
        return
    pid, tok = load_cfg()
    if p.get('image'):
        raw = open(os.path.join(PICS, p['image']), 'rb').read()
        kind = 'image/jpeg' if p['image'].lower().endswith(('.jpg', '.jpeg')) else 'image/png'
        r = call(tok, pid + '/photos', data={'caption': text, 'published': 'true'}, files={'source': (p['image'], raw, kind)})
    else:
        r = call(tok, pid + '/feed', data={'message': text})
    if 'error' in r:
        sys.exit('Facebook said: %s' % r['error'].get('message'))
    print('posted to the Page: %s' % (r.get('post_id') or r.get('id')))


if __name__ == '__main__':
    main()
