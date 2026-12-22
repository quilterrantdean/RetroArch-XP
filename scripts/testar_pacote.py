#!/usr/bin/env python3
"""Arranca o pacote no Wine e confirma o basico com cada core:

  - o core abre um jogo e o jogo fica a correr;
  - com um filtro de video activo, no driver d3d8, o menu (F1) aparece no ecra;
  - o RetroArch fecha sem ficar preso.

  scripts/testar_pacote.py <pasta do pacote>

Precisa do wine de 32 bits, do Xvfb, do xdotool e do ImageMagick. O Wine nao e um Windows XP: isto
apanha um pacote que nao arranca, nao substitui experimenta-lo no computador.
"""
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CINEMA = os.path.join(RAIZ, 'cores/mgba/cinema')
LARGURA, ALTURA, BLOCO = 640, 480, 40
PORTA = 55355


def rom_mega_drive():
    """So o cabecalho e um salto para si proprio."""
    r = bytearray(0x400)
    r[0:8] = bytes.fromhex('00FF0000' '00000200')  # pilha e inicio
    r[0x100:0x110] = b'SEGA MEGA DRIVE '
    r[0x1A0:0x1B0] = bytes.fromhex('00000000' '000003FF' '00FF0000' '00FFFFFF')
    r[0x1F0:0x1F3] = b'JUE'
    r[0x200:0x202] = bytes.fromhex('60FE')
    return bytes(r)


def rom_super_nintendo():
    """O mesmo, em LoROM."""
    r = bytearray(0x8000)
    r[0:2] = bytes.fromhex('80FE')
    r[0x7FC0:0x7FD5] = b'TESTE'.ljust(21)
    r[0x7FD5:0x7FDA] = bytes([0x20, 0, 5, 0, 1])
    r[0x7FDC:0x7FE0] = bytes.fromhex('FFFF0000')
    r[0x7FFC:0x7FFE] = bytes.fromhex('0080')
    return bytes(r)


def comando(texto, resposta=False):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.settimeout(0.5)
        s.sendto(texto.encode() + b'\n', ('127.0.0.1', PORTA))
        try:
            return s.recvfrom(4096)[0].decode(errors='replace') if resposta else ''
        except socket.timeout:
            return ''


def f1():
    """A tecla, e nao o comando de rede MENU_TOGGLE: esse e atendido a meio do quadro do core,
    e um menu que nao aparece com a tecla pode aparecer com ele."""
    subprocess.run(['xdotool', 'keydown', 'F1'], check=True)
    time.sleep(0.15)
    subprocess.run(['xdotool', 'keyup', 'F1'], check=True)


def ecra():
    """A cor media de cada bloco do ecra."""
    ppm = subprocess.run(['import', '-window', 'root', '-depth', '8', 'rgb:-'],
                         check=True, stdout=subprocess.PIPE).stdout
    assert len(ppm) == LARGURA * ALTURA * 3, 'ecra com %d bytes' % len(ppm)
    blocos = []
    for y in range(0, ALTURA, BLOCO):
        for x in range(0, LARGURA, BLOCO):
            pontos = b''.join(ppm[(l * LARGURA + x) * 3:(l * LARGURA + x + BLOCO) * 3]
                              for l in range(y, y + BLOCO, 4))
            blocos.append(tuple(sum(pontos[c::3]) * 3 / len(pontos) for c in range(3)))
    return blocos


def diferentes(a, b):
    return sum(max(abs(p - q) for p, q in zip(x, y)) > 8 for x, y in zip(a, b))


def espera(condicao, segundos):
    fim = time.time() + segundos
    while time.time() < fim:
        if condicao():
            return True
        time.sleep(0.5)
    return False


def experimenta(pasta, core, jogo):
    """None se correu bem, ou o que falhou."""
    cfg = os.path.join(pasta, 'teste.cfg')
    with open(cfg, 'w') as f:
        for k, v in {'video_driver': 'd3d8', 'video_fullscreen': 'true',
                     'video_windowed_fullscreen': 'true', 'video_vsync': 'true',
                     'video_filter': ':\\filters\\video\\Scanline2x.filt',
                     'menu_driver': 'rgui', 'rgui_show_start_screen': 'false',
                     'menu_enable_widgets': 'false', 'video_font_enable': 'false',
                     'audio_driver': 'null', 'audio_enable': 'false',
                     'input_joypad_driver': 'null', 'pause_nonactive': 'false',
                     'quit_press_twice': 'false', 'config_save_on_exit': 'false',
                     'network_cmd_enable': 'true', 'network_cmd_port': str(PORTA)}.items():
            f.write('%s = "%s"\n' % (k, v))
    ra = subprocess.Popen(['wine', 'retroarch.exe', '--config', 'teste.cfg', '--verbose',
                           '-L', 'cores\\%s_libretro.dll' % core, 'Z:' + jogo],
                          cwd=pasta, stdout=open(cfg + '.log', 'w'), stderr=subprocess.STDOUT)
    try:
        def a_correr():
            return ra.poll() is not None or \
                comando('GET_STATUS', True).startswith('GET_STATUS PLAYING')
        if not espera(a_correr, 90) or ra.poll() is not None:
            if ra.poll() is not None:
                return 'o jogo nao chegou a correr (saiu com codigo %d)' % ra.returncode
            return 'o jogo nao chegou a correr (pendurado)'
        time.sleep(3)
        antes = ecra()
        f1()
        if not espera(lambda: diferentes(antes, ecra()) > len(antes) // 3, 15):
            return 'o menu nao apareceu'
        f1()
        if not espera(lambda: diferentes(antes, ecra()) < len(antes) // 10, 15):
            return 'o jogo nao voltou depois do menu'
        comando('QUIT')
        try:
            if ra.wait(10):
                return 'saiu com o codigo %d' % ra.returncode
        except subprocess.TimeoutExpired:
            return 'nao fechou em 10 s'
        return None
    finally:
        if ra.poll() is None:
            ra.kill()
            ra.wait()


def main():
    tmp = tempfile.mkdtemp()
    pasta = os.path.join(tmp, 'RetroArch')
    shutil.copytree(sys.argv[1], pasta)  # o que ele criar nao entra no pacote
    md, sfc = os.path.join(tmp, 'teste.md'), os.path.join(tmp, 'teste.sfc')
    with open(md, 'wb') as f:
        f.write(rom_mega_drive())
    with open(sfc, 'wb') as f:
        f.write(rom_super_nintendo())
    gba = os.path.join(CINEMA, 'gba/obj/2d-wrap/test.gba')
    gb = os.path.join(CINEMA, 'gb/acid/dmg-acid2/test.gb')
    os.environ.update(DISPLAY=':98', WINEDEBUG='-all', LIBGL_ALWAYS_SOFTWARE='1',
                      WINEARCH='win32', WINEPREFIX=os.path.join(tmp, 'wine'))
    xvfb = subprocess.Popen(['Xvfb', ':98', '-screen', '0', '%dx%dx24' % (LARGURA, ALTURA),
                             '-nolisten', 'tcp'], stderr=subprocess.DEVNULL)
    falhas = 0
    try:
        time.sleep(2)
        subprocess.run(['wineboot', '-i'], timeout=300, check=True)
        for core, jogo in (('gpsp', gba), ('mgba', gba), ('mgba', gb),
                           ('genesis_plus_gx', md), ('snes9x', sfc)):
            erro = experimenta(pasta, core, jogo)
            print('%-16s %-10s %s' % (core, os.path.splitext(jogo)[1], erro or 'ok'), flush=True)
            if erro:
                falhas += 1
                print('::error title=%s::%s' % (core, erro))
                with open(os.path.join(pasta, 'teste.cfg.log'), errors='replace') as f:
                    linhas = f.readlines()[-40:]
                print(''.join(linhas))
                # O fim do log tambem vai em anotacoes: nem sempre se
                # consegue ir buscar o log completo do job.
                for linha in linhas:
                    linha = linha.rstrip('\r\n').replace('%', '%25')
                    if linha.strip():
                        print('::notice::LOG %s::%s' % (core, linha))
    finally:
        subprocess.run(['wineserver', '-k'])
        xvfb.terminate()
        xvfb.wait()
        shutil.rmtree(tmp, ignore_errors=True)
    return 1 if falhas else 0


if __name__ == '__main__':
    sys.exit(main())
