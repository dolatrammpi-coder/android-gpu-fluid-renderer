#!/usr/bin/env python3
"""Termux client: Python standard library only. No token/config dependency."""
import base64
import argparse
import json
import sys
import urllib.request
import urllib.error

BASE = 'http://127.0.0.1:8085'

def call(command, arguments=None):
    request = urllib.request.Request(BASE + '/v1/call', data=json.dumps({'command': command, 'arguments': arguments or {}}).encode(), headers={'Content-Type': 'application/json'})
    with urllib.request.urlopen(request, timeout=60) as response:
        value = json.load(response)
    if not value.get('ok'):
        raise ValueError(value.get('error', 'Command failed'))
    return value

def value(text):
    if text.startswith('@'):
        with open(text[1:], encoding='utf-8') as source:
            return json.load(source)
    return json.loads(text)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', help='screenshot, state, tools, patch, validate, set, object, camera, seek, play, pause, undo, redo, select, save-copy, log, call')
    parser.add_argument('args', nargs='*')
    args = parser.parse_args()
    command, rest = args.command, args.args
    if command == 'screenshot':
        result = call('preview.screenshot', {'resolution':'1080p'} if len(rest)>1 and rest[1]=='1080p' else {})
        png = base64.b64decode(result.pop('png_base64'), validate=True)
        with open(rest[0], 'xb') as destination:
            destination.write(png)
        result['saved_to'] = rest[0]
        return result
    if command == 'tools':
        with urllib.request.urlopen(BASE + '/v1/tools', timeout=10) as response:
            return json.load(response)
    if command in ('state', 'log', 'save-copy'):
        return call({'state':'scene.get', 'log':'server.log', 'save-copy':'project.save_copy'}[command])
    if command == 'call':
        return call(rest[0], value(rest[1]) if len(rest)>1 else {})
    if command in ('play', 'pause'):
        return call('preview.play', {'playing': command == 'play'})
    if command == 'seek':
        return call('preview.seek', {'seconds':float(rest[0])})
    if command == 'select':
        return call('scene.select', {'model_key':rest[0], **({'node':int(rest[1]), 'name':rest[2]} if len(rest)>1 else {})})
    state = call('scene.get')
    lease = {'revision':state['revision']}
    if command in ('undo', 'redo'):
        return call('history.' + command, lease)
    if command in ('patch', 'validate'):
        ops = value(rest[0])
    elif command == 'set':
        ops = [{'op':'add', 'path':rest[0], 'value':value(rest[1])}]
    elif command == 'object':
        # Supply stable model key + a full transform JSON object (translation/rotation_deg/scale).
        objects = state['layer']['objects']
        index = next(i for i,o in enumerate(objects) if ('copy:'+o['copy_id'] if o['copy_id'] else 'source:'+str(o['source_index'])) == rest[0])
        ops = [{'op':'replace', 'path':f'/objects/{index}/transform', 'value':value(rest[1])}]
    elif command == 'camera':
        ops = [{'op':'add', 'path':'/camera', 'value':value(rest[0])}]
        # Fixed shot explicitly replaces camera animation/follow in one batch.
        ops += [{'op':'remove', 'path':'/'+k} for k in ('camera_track', 'follow') if k in state['layer']]
    else:
        raise ValueError('Unknown command; use --help')
    return call('scene.validate' if command == 'validate' else 'scene.patch', {**lease, 'ops':ops})

if __name__ == '__main__':
    try:
        print(json.dumps(main(), ensure_ascii=False, indent=2))
    except (ValueError, IndexError, KeyError, StopIteration, OSError, urllib.error.URLError) as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
