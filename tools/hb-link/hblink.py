#!/usr/bin/env python3
"""HB Link: local serial companion for Mellivora OS."""
import argparse
import binascii
import glob
import hashlib
import json
import datetime
import subprocess
import os
import sys
import time
from pathlib import Path

def ports():
    return sorted(set(glob.glob('/dev/cu.usb*') + glob.glob('/dev/ttyUSB*') +
                      glob.glob('/dev/ttyACM*')))

def connect(port, baud):
    try:
        import serial
    except ImportError:
        raise SystemExit('Install pyserial: python3 -m pip install pyserial')
    return serial.Serial(port, baudrate=baud, timeout=.1, write_timeout=5)

def paced(s, command):
    for b in (command+'\r').encode():
        s.write(bytes([b]))
        time.sleep(.05)

def reply(s, timeout=45):
    end=time.monotonic()+timeout
    out=bytearray()
    while time.monotonic()<end:
        out.extend(s.read(s.in_waiting or 1))
        if out.rstrip().endswith(b'>') and b'\n' in out:
            return bytes(out)
    raise TimeoutError('No shell prompt: '+out.decode(errors='replace'))

def command(s, line):
    paced(s,line)
    return reply(s)

def packet(number, data, size=128):
    if len(data)>size: raise ValueError('block too long')
    data=data.ljust(size,b'\x1a')
    return bytes([1 if size==128 else 2,number&255,255-(number&255)])+data+binascii.crc_hqx(data,0).to_bytes(2,'big')

def wait_for(s, values, timeout=15):
    end=time.monotonic()+timeout
    while time.monotonic()<end:
        b=s.read(1)
        if b and b[0] in values: return b[0]
    raise TimeoutError('Transfer handshake timed out')

def transmit(s, frame):
    for _ in range(4):
        # Pace bytes for the polling-only firmware UART receiver.
        for b in frame:
            s.write(bytes([b]))
            time.sleep(.003)
        status=wait_for(s,{6,21,24})
        if status==6:return
        if status==24:raise RuntimeError('Receiver cancelled')
    raise RuntimeError('CRC retry limit exceeded')

def upload(s, path, destination, transport):
    path=Path(path)
    data=path.read_bytes()
    if not data: raise ValueError('Empty transfers are unsupported by current firmware')
    if not destination.startswith('/') or any(c.isspace() for c in destination):
        raise ValueError('Use an absolute destination without whitespace')
    # Receiver overwrites its target; use a fresh destination only.
    check=command(s,'cat '+destination)
    if b'not found' not in check.lower():
        raise RuntimeError('Destination not confirmed absent; refusing overwrite: '+repr(check))
    paced(s,'ymodem recv '+destination+' -p '+transport)
    try:
        wait_for(s,{67})
        meta=path.name.encode()+b'\0'+str(len(data)).encode()+b'\0'
        transmit(s,packet(0,meta.ljust(128,b'\0')))
        wait_for(s,{67})
        for i,start in enumerate(range(0,len(data),128),1):
            transmit(s,packet(i,data[start:start+128]))
        s.write(b'\x04')
        status=wait_for(s,{6,21,24})
        if status==21:
            s.write(b'\x04'); status=wait_for(s,{6,24})
        if status!=6:raise RuntimeError('Transfer cancelled')
        wait_for(s,{67})
        # Current Mellivora receiver accepts a second EOT to end its session.
        s.write(b'\x04'); wait_for(s,{6,24})
        return reply(s)
    except Exception:
        s.write(b'\x18\x18')
        raise

def read_exact(s,n,timeout=15):
    out=bytearray(); end=time.monotonic()+timeout
    while len(out)<n and time.monotonic()<end:
        out.extend(s.read(n-len(out)))
    if len(out)!=n: raise TimeoutError("Incomplete packet")
    return bytes(out)

def receive_packet(s,header):
    size=128 if header==1 else 1024
    raw=read_exact(s,size+4)
    if raw[0]+raw[1]!=255 or binascii.crc_hqx(raw[2:-2],0)!=int.from_bytes(raw[-2:],"big"):
        raise ValueError("Bad packet CRC or sequence")
    return raw[0],raw[2:-2]

def download(s,source,target,transport):
    target=Path(target)
    if target.exists(): raise FileExistsError(target)
    if not source.startswith("/") or any(c.isspace() for c in source): raise ValueError("Use absolute path without whitespace")
    paced(s,"ymodem send "+source+" -p "+transport)
    time.sleep(2)
    s.reset_input_buffer()
    s.write(b"C")
    try:
        h=wait_for(s,{1,2,24})
        if h==24:raise RuntimeError("Cancelled")
        num,meta=receive_packet(s,h)
        if num!=0:raise ValueError("Expected metadata")
        fields=meta.split(b"\0",2)
        length=int(fields[1].split()[0])
        if length<0 or length>32*1024*1024:raise ValueError("Invalid file length")
        s.write(b"\x06");time.sleep(.08);s.write(b"C")
        data=bytearray();seq=1
        while True:
            h=wait_for(s,{1,2,4,24})
            if h==24:raise RuntimeError("Cancelled")
            if h==4:break
            try:num,chunk=receive_packet(s,h)
            except ValueError:s.write(b"\x15");continue
            if num==seq&255:
                data.extend(chunk[:length-len(data)]);seq+=1
            elif num!=(seq-1)&255:
                s.write(b"\x15");continue
            s.write(b"\x06")
        if len(data)!=length:raise ValueError("Incomplete file")
        s.write(b"\x06");time.sleep(.08);s.write(b"C")
        h=wait_for(s,{1,2,24})
        if h==24:raise RuntimeError("Cancelled")
        num,meta=receive_packet(s,h)
        if num!=0 or meta[0]!=0:raise ValueError("Expected end of batch")
        s.write(b"\x06")
        response=reply(s)
        with target.open("xb") as f:f.write(data)
        return response
    except Exception:
        s.write(b"\x18\x18");raise

def archive_file(s,source,directory,transport):
    root=Path(directory)
    stamp=datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
    bundle=root/("picocalc-"+stamp);bundle.mkdir(parents=True)
    name=source.rsplit("/",1)[-1]
    if not name or name in (".",".."):raise ValueError("Invalid source")
    target=bundle/name
    download(s,source,target,transport)
    manifest={"source":"Mellivora PicoCalc","remote_path":source,"captured_utc":stamp,
              "sha256":hashlib.sha256(target.read_bytes()).hexdigest(),"bytes":target.stat().st_size}
    (bundle/"manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")
    print(bundle)
    return bundle

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port');p.add_argument('--baud',type=int,default=115200)
    sub=p.add_subparsers(dest='action',required=True)
    sub.add_parser('ports');sub.add_parser('shell');sub.add_parser('diagnose')
    c=sub.add_parser('exec');c.add_argument('command')
    u=sub.add_parser('put');u.add_argument('file');u.add_argument('destination');u.add_argument('--transport',choices=['uart0','uart1','usb'],default='usb')
    g=sub.add_parser('get');g.add_argument('source');g.add_argument('destination');g.add_argument('--transport',default='usb',choices=['usb','uart0','uart1'])
    ar=sub.add_parser('archive');ar.add_argument('source');ar.add_argument('directory');ar.add_argument('--transport',default='usb',choices=['usb','uart0','uart1'])
    a=p.parse_args()
    if a.action=='ports':
        print('\n'.join(ports()));return
    if not a.port:p.error('--port is required; use ports to list candidates')
    with connect(a.port,a.baud) as s:
        if a.action=='shell':
            while True:
                try:line=input('HB Link > ')
                except (EOFError,KeyboardInterrupt):break
                if line==':quit':break
                print(command(s,line).decode(errors='replace'),end='')
        elif a.action=='diagnose':
            for line in ('version','sysinfo','pwd','uptime'):
                print(command(s,line).decode(errors='replace'),end='')
        elif a.action=='exec':print(command(s,a.command).decode(errors='replace'),end='')
        elif a.action=='get':print(download(s,a.source,a.destination,a.transport).decode(errors='replace'),end='')
        elif a.action=='archive':archive_file(s,a.source,a.directory,a.transport)
        elif a.action=='put':print(upload(s,a.file,a.destination,a.transport).decode(errors='replace'),end='')
if __name__=='__main__':main()
