#!/usr/bin/env python3
"""端末と swtpm の間に入り、TPM のコマンドと応答を 1 か所だけ書き換える試験用の中継。

    tpm_proxy.py MODE LISTEN_SOCK TPM_SOCK [OTHER_TPM_SOCK]

攻撃者が端末のソフトウェアを自由に変えられる状況を、製品のコードを変えずに作る。
制御用のソケット（<LISTEN_SOCK>.ctrl）は、TPM_SOCK のものへのリンクを別に置く。

MODE:
    pass       何も変えない（対照）
    signature  TPM2_Quote の応答の署名を 1 ビット変える
    nonce      TPM2_Quote に渡す qualifyingData を 1 ビット変える（署名は正しい）
    replay     最初の TPM2_Quote の応答を記録し、2 回目からはそれを返す
    pcr        TPM2_PCR_Read の応答を、最初に読んだ値で置き換える（値だけを偽る）
    ak         TPM2_Quote の署名鍵を、ハンドル 0x81010003 の鍵に変える
    other      TPM2_Quote と TPM2_PCR_Read を OTHER_TPM_SOCK の TPM で実行する
"""
import socket
import struct
import sys

CC_QUOTE, CC_PCR_READ = 0x158, 0x17E
HEADER = 10  # tag 2、長さ 4、コマンドコードか応答コード 4
UNREGISTERED_AK = 0x81010003


def receive(conn):
    """1 つのコマンドか応答を読む。相手が閉じたら None。"""
    data = b""
    need = HEADER
    while len(data) < need:
        chunk = conn.recv(need - len(data))
        if not chunk:
            return None
        data += chunk
        if len(data) == HEADER:
            need = struct.unpack(">I", data[2:6])[0]
    return data


def flip(data, position):
    changed = bytearray(data)
    changed[position] ^= 1
    return bytes(changed)


def exchange(tpm, command):
    tpm.sendall(command)
    return receive(tpm)


def connect(path):
    conn = socket.socket(socket.AF_UNIX)
    conn.connect(path)
    return conn


def handle(mode, command, tpm, other_path, saved):
    code = struct.unpack(">I", command[6:10])[0]
    if code == CC_QUOTE:
        # ヘッダ、signHandle 4、authorizationSize 4、認可、qualifyingData（長さ 2 + 値）、…
        parameters = HEADER + 8 + struct.unpack(">I", command[HEADER + 4:HEADER + 8])[0]
        if mode == "nonce":
            command = flip(command, parameters + 2)
        elif mode == "ak":
            command = command[:HEADER] + struct.pack(">I", UNREGISTERED_AK) + command[HEADER + 4:]
    if mode == "other" and code in (CC_QUOTE, CC_PCR_READ):
        with connect(other_path) as other:
            return exchange(other, command)
    response = exchange(tpm, command)
    if response is None or struct.unpack(">I", response[6:10])[0] != 0:
        return response
    if mode == "replay" and code == CC_QUOTE or mode == "pcr" and code == CC_PCR_READ:
        return saved.setdefault(code, response)
    if mode == "signature" and code == CC_QUOTE:
        # ヘッダ、parameterSize 4、TPM2B_ATTEST、TPMT_SIGNATURE（方式 2、ハッシュ 2、r の長さ 2、r、…）
        quoted = struct.unpack(">H", response[HEADER + 4:HEADER + 6])[0]
        return flip(response, HEADER + 6 + quoted + 6 + 8)
    return response


def main():
    mode, listen_path, tpm_path = sys.argv[1:4]
    other_path = sys.argv[4] if len(sys.argv) > 4 else None
    assert mode in ("pass", "signature", "nonce", "replay", "pcr", "ak", "other"), mode
    saved = {}
    listener = socket.socket(socket.AF_UNIX)
    listener.bind(listen_path)
    listener.listen()
    while True:
        client, _ = listener.accept()
        with client, connect(tpm_path) as tpm:
            while (command := receive(client)) is not None:
                response = handle(mode, command, tpm, other_path, saved)
                if response is None:
                    break
                client.sendall(response)


if __name__ == "__main__":
    main()
