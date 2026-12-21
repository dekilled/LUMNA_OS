#!/usr/bin/env python3
"""Os discos no seletor de arquivos do sistema (atlas --escolher=...): o seletor não abre no Início (onde ficam os cartões de unidade), então a lateral dele tem uma
seção "Dispositivos": as unidades montadas (tocar abre) e o pendrive ligado e ainda não montado (tocar monta, com o udisksctl de mentira, e abre a pasta).
Sem isso o seletor de upload dos apps não mostrava HDD, SSD nem pendrive.
python3 teste_escolher_discos.py PASTA_DO_ORBIT PASTA_RUN CASA"""
import os, sys, time

# a classe Seletor (e os ajudantes) é a do teste_escolher.py: tudo até o primeiro caso
exec(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "teste_escolher.py")).read().split("# 1. abrir um arquivo")[0])

fake = os.environ["FAKE_DISCOS_DIR"]
registro = f"{fake}/udisksctl.log"
for f in (registro, f"{fake}/estado"):
    try:
        os.remove(f)
    except OSError:
        pass

s = Seletor("--escolher=abrir", f"--pasta={docs}", "--titulo=Escolha um arquivo")
# 1. a lateral mostra as unidades montadas (no teste, pelo menos a do sistema, "/") e o pendrive que está ligado e não montado (a lista se refaz em até uns 3 s)
if not s.espera(lambda: s.pos("l-un/0") is not None, 6):
    falha("a lateral do seletor devia listar a unidade montada (Dispositivos > Sistema)")
if not s.espera(lambda: s.pos("l-disco/0") is not None, 8):
    falha("a lateral do seletor devia listar o pendrive ligado e não montado")
else:
    if os.path.exists(registro) and "mount" in open(registro).read():
        falha("só aparecer não monta")
    # 2. tocar nele monta (udisksctl mount -b /dev/sdb1) e o seletor abre a pasta onde ficou
    s.clica("l-disco/0")
    if not s.espera(lambda: os.path.exists(registro) and "mount -b /dev/sdb1" in open(registro).read(), 4):
        falha("tocar no disco da lateral devia montar o pendrive com o udisks")
    if not s.espera(lambda: s.estado().get("pasta") == f"{fake}/PENDRIVE", 4):
        falha(f"depois de montar, o seletor devia abrir a pasta do pendrive (está em {s.estado().get('pasta')})")
s.fecha()

if falhas:
    print(f"{len(falhas)} falha(s)")
    sys.exit(1)
print("seletor de arquivos (discos na lateral): ok")
