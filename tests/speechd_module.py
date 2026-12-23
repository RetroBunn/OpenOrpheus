"""Test sd_openorpheus, the Speech Dispatcher module, without Speech Dispatcher.

    python3 tests/speechd_module.py build/linux/sd_openorpheus [--wav FOLDER]

Runs the module as the server does and speaks its protocol on its pipes: the
start, the settings, the voice lists, messages with marks and breaks, stop,
pause, characters, keys, capitals, wrong input and the end. Checks every reply
and event, how soon sound and silence come, and that each message ends once.
With --wav it keeps each message's sound, to listen to.

Standard library only.
"""
import argparse
import array
import os
import queue
import subprocess
import sys
import tempfile
import threading
import time
import wave

FAILED = []


def check(what, ok, detail=''):
    print(f"{'pass' if ok else 'FAIL'}  {what}" + (f": {detail}" if detail else ''))
    if not ok:
        FAILED.append(what)


class Module:
    def __init__(self, path, env=None):
        self.p = subprocess.Popen([path, 'openorpheus.conf'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, env=env)
        self.q = queue.Queue()
        self.errors = []
        threading.Thread(target=self._read, daemon=True).start()
        threading.Thread(target=lambda: self.errors.extend(self.p.stderr), daemon=True).start()

    def _read(self):
        """Each reply or event whole: lines `NNN-...` up to one `NNN ...`."""
        lines = []
        while True:
            line = self.p.stdout.readline()
            if not line:
                self.q.put((time.monotonic(), None))
                return
            if line.startswith(b'705-AUDIO\0'):
                line = line[:-1]  # the sound is escaped, so it has no line's end of its own
                lines.append(line)
                continue
            lines.append(line.rstrip(b'\n'))
            if line[3:4] == b' ':
                self.q.put((time.monotonic(), lines))
                lines = []

    def send(self, s):
        self.p.stdin.write(s if isinstance(s, bytes) else s.encode())
        self.p.stdin.flush()

    def get(self, timeout=10):
        return self.q.get(timeout=timeout)

    def reply(self, timeout=10):
        got = self.get(timeout)[1]
        return got[-1].decode() if got else None

    def ask(self, command, data=None):
        """A command, and with `data` its lines after the first reply."""
        self.send(command + '\n')
        if data is None:
            return self.reply()
        first = self.reply()
        self.send(data + '\n.\n')
        return first, self.reply()

    def set(self, **kv):
        base = dict(pitch=0, pitch_range=0, rate=0, volume=100, punctuation_mode='none', spelling_mode='off',
                    cap_let_recogn='none', voice='male1', language='en-US', synthesis_voice='NULL')
        base.update(kv)
        return self.ask('SET', '\n'.join(f'{k}={v}' for k, v in base.items()))

    def events(self, timeout=20, on_event=None):
        """A message's events up to its end: [(time, name, detail)] and its sound."""
        out, pcm, rate = [], array.array('h'), 0
        while True:
            t, lines = self.get(timeout)
            if lines is None:
                out.append((t, 'GONE', ''))
                return out, pcm, rate
            code = lines[-1][:3].decode()
            if code == '705':
                fields = dict(x[4:].split(b'=', 1) for x in lines[:-2])
                raw = lines[-2][len(b'705-AUDIO\0'):]
                data, k = bytearray(), 0
                parts = raw.split(b'\x7d')
                data += parts[0]
                for part in parts[1:]:
                    data.append(part[0] ^ 0x20)
                    data += part[1:]
                n = int(fields[b'num_samples'])
                if len(data) != 2 * n or fields[b'bits'] != b'16' or fields[b'num_channels'] != b'1':
                    out.append((t, 'BAD AUDIO', f'{len(data)} bytes for {n} samples'))
                rate = int(fields[b'sample_rate'])
                pcm.frombytes(bytes(data))
                out.append((t, 'audio', n))
            else:
                name = {'700': 'mark', '701': 'begin', '702': 'end', '703': 'stop', '704': 'pause'}.get(code, code)
                out.append((t, name, lines[0][4:].decode() if len(lines) > 1 else ''))
                if on_event:
                    on_event(out[-1])
                if name in ('end', 'stop', 'pause'):
                    return out, pcm, rate


def names(events):
    return [e[1] + (':' + e[2] if e[1] == 'mark' else '') for e in events if e[1] != 'audio']


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('module')
    ap.add_argument('--wav')
    args = ap.parse_args()
    home = tempfile.TemporaryDirectory()
    env = dict(os.environ, XDG_CONFIG_HOME=home.name, LANG='en_US.UTF-8')
    env.pop('LC_ALL', None)
    env.pop('LC_MESSAGES', None)

    t0 = time.monotonic()
    m = Module(args.module, env)
    kept = [0]

    def say(text, command='SPEAK', **settings):
        m.set(**settings)
        t = time.monotonic()
        replies = m.ask(command, text)
        events, pcm, rate = m.events() if replies[1] == '200 OK SPEAKING' else ([], array.array('h'), 0)
        if args.wav and pcm:
            os.makedirs(args.wav, exist_ok=True)
            kept[0] += 1
            with wave.open(os.path.join(args.wav, f'{kept[0]:02d}.wav'), 'wb') as w:
                w.setnchannels(1)
                w.setsampwidth(2)
                w.setframerate(rate)
                w.writeframes(pcm.tobytes())
        return replies, events, pcm, rate, t

    r = m.ask('INIT')
    check('INIT', r == '299 OK LOADED SUCCESSFULLY', f'{r}, {1000 * (time.monotonic() - t0):.0f} ms after the start')
    r = m.ask('AUDIO', 'audio_output_method=server')
    check('AUDIO through the server', r == ('207 OK RECEIVING AUDIO SETTINGS', '203 OK AUDIO INITIALIZED'), str(r))
    r = m.ask('LOGLEVEL', 'log_level=3')
    check('LOGLEVEL', r == ('207 OK RECEIVING LOGLEVEL SETTINGS', '203 OK LOGLEVEL SET'), str(r))
    r = m.set()
    check('SET', r == ('203 OK RECEIVING SETTINGS', '203 OK SETTINGS RECEIVED'), str(r))
    check('SET with a value it cannot have', m.ask('SET', 'rate=400')[1] == '303 ERROR INVALID PARAMETER OR VALUE')
    check('SET without a value', m.ask('SET', 'rate')[1] == '302 ERROR BAD SYNTAX')
    check('an unknown command', m.ask('FLY') == '300 ERR UNKNOWN COMMAND')

    def voices(what=''):
        m.send(('LIST VOICES ' + what).strip() + '\n')
        got = m.get()[1]
        return [x[4:].decode().split('\t') for x in got[:-1]], got[-1].decode()
    all_voices, r = voices()
    check('LIST VOICES', r == '200 OK VOICE LIST SENT' and all(len(v) == 3 for v in all_voices),
          f'{len(all_voices)} voices, {len({v[1] for v in all_voices})} languages')
    check('no name twice in a language', len({(v[0].lower(), v[1]) for v in all_voices}) == len(all_voices))
    for asked, tag in (('en-US', 'en-US'), ('en', 'en-US'), ('es-MX', 'es-MX'), ('es-ES', 'es-ES'), ('pt', 'pt-BR')):
        got, r = voices(asked)
        check(f'LIST VOICES {asked}', bool(got) and {v[1] for v in got} == {tag}, f'{len(got)} voices, all {tag}')
    check('LIST VOICES of a language there is none for', voices('ja')[1] == '304 CANT LIST VOICES')

    r, ev, pcm, rate, t = say('<speak>Hello.<mark name="__spd_0"/> This is <mark name="x&amp;y"/>a test.</speak>')
    check('a message', names(ev) == ['begin', 'mark:__spd_0', 'mark:x&y', 'end'] and len(pcm) > rate, str(names(ev)))
    first = next(e[0] for e in ev if e[1] == 'audio')
    check('its sound comes soon', first - t < 0.15, f'{1000 * (first - t):.0f} ms after SPEAK')
    check('it starts without silence', max(abs(x) for x in pcm[:rate // 100]) > 31)

    r, ev, pcm, rate, t = say('<speak>Hello.<mark name="__spd_0"/> This is a test.</speak>')
    r, ev, pcm2, rate, t = say('<speak>Hello.<mark name="__spd_0"/> <break time="500ms"/>This is a test.</speak>')
    check('a break', abs(len(pcm2) - len(pcm) - rate // 2) < rate // 20, f'{1000 * (len(pcm2) - len(pcm)) // rate} ms longer')

    r, ev, pcm, rate, t = say('<speak></speak>')
    check('an empty message', r[1] == '200 OK SPEAKING' and names(ev) == ['begin', 'end'], str((r, names(ev))))
    r, ev, pcm, rate, t = say('<speak>  <mark name="a"/> </speak>')
    check('a message of marks alone', names(ev) == ['begin', 'mark:a', 'end'], str(names(ev)))
    m.send('SPEAK\n')
    m.reply()
    m.send('.\n')
    check('no message at all', m.reply() == '301 ERROR CANT SPEAK')
    r, ev, pcm, rate, t = say('..A line that starts with a dot.')
    check('a line that starts with a dot', names(ev) == ['begin', 'end'] and len(pcm) > rate, str(names(ev)))
    check('two lines for a character', say('a\nb', 'CHAR')[0][1] == '305 DATA MORE THAN ONE LINE')

    for command, text in (('CHAR', 'a'), ('CHAR', 'space'), ('CHAR', 'ñ'), ('KEY', 'control_a'), ('KEY', 'space'),
                          ('KEY', 'Return'), ('SOUND_ICON', 'message')):
        r, ev, pcm, rate, t = say(text, command)
        check(f'{command} {text}', names(ev) == ['begin', 'end'] and len(pcm) > rate // 20,
              f'{1000 * len(pcm) // max(rate, 1)} ms of sound')
    lengths = [len(say('B', 'CHAR', cap_let_recogn=c)[2]) for c in ('none', 'spell', 'icon')]
    check('capitals', lengths[1] > lengths[0] and lengths[2] > lengths[0], f'none, spell, icon: {lengths}')
    lengths = [len(say('<speak>cat</speak>', spelling_mode=c)[2]) for c in ('off', 'on')]
    check('spelling', lengths[1] > 1.5 * lengths[0], str(lengths))
    lengths = [len(say('<speak>One two three four five six.</speak>', rate=c)[2]) for c in (-50, 0, 50, 100)]
    check('rates', lengths[0] > lengths[1] > lengths[2] > lengths[3], str(lengths))
    peaks = [max(abs(x) for x in say('<speak>One two three.</speak>', volume=c)[2] or [0]) for c in (-50, 0, 100)]
    check('volumes', peaks[0] < peaks[1] < peaks[2], str(peaks))

    long_text = '<speak>' + ' '.join(f'This is sentence number {k}.<mark name="__spd_{k}"/>' for k in range(200)) + '</speak>'
    late = []
    for wait in (0.0, 0.01, 0.05, 0.3, 1.0):
        m.set()
        m.ask('SPEAK', long_text)
        time.sleep(wait)
        t = time.monotonic()
        m.send('STOP\n')
        ev, pcm, rate = m.events()
        late.append(1000 * (ev[-1][0] - t))
        check(f'STOP after {1000 * wait:.0f} ms', ev[-1][1] == 'stop', f'{late[-1]:.0f} ms, {len(pcm)} samples')
        r, ev, pcm, rate, t = say('<speak>After it.</speak>')
        check('  the next message', names(ev) == ['begin', 'end'], str(names(ev)))
    check('stops are quick', max(late) < 100, f'at most {max(late):.0f} ms')

    m.set()
    m.ask('SPEAK', long_text)
    time.sleep(0.05)
    m.send('PAUSE\n')
    ev, pcm, rate = m.events()
    check('PAUSE at a mark', ev[-1][1] == 'pause' and ev[-2][1] == 'mark' and ev[-2][2].startswith('__spd_'),
          str(names(ev)[-2:]))
    m.send('STOP\nPAUSE\n')  # with nothing said: no events
    r, ev, pcm, rate, t = say('<speak>Still here.</speak>')
    check('STOP and PAUSE with nothing said', names(ev) == ['begin', 'end'], str(names(ev)))

    # what a screen reader does: each message stopped by the next
    t, ends = time.monotonic(), []
    for k in range(60):
        m.set(rate=30)
        m.ask('SPEAK', f'<speak>Item {k} of a long list of items.</speak>')
        time.sleep(0.02 * (k % 5))
        m.send('STOP\n')
        ends.append(m.events()[0][-1][1])
    check('60 messages stopped by the next', set(ends) <= {'stop', 'end'} and len(ends) == 60,
          f'{time.monotonic() - t:.1f} s')

    m.set()
    m.ask('SPEAK', long_text)
    t = time.monotonic()
    m.send('QUIT\n')
    while m.get()[1] is not None:
        pass
    code = m.p.wait(5)
    check('QUIT while it speaks', code == 0, f'exit {code}, {1000 * (time.monotonic() - t):.0f} ms')
    m2 = Module(args.module, env)
    m2.ask('INIT')
    m2.p.stdin.close()
    check('the server gone', m2.p.wait(5) == 0)
    check('nothing in the log', not m.errors, b''.join(m.errors).decode(errors='replace'))
    print(f"{len(FAILED)} failed" if FAILED else 'all passed')
    return 1 if FAILED else 0


if __name__ == '__main__':
    sys.exit(main())
