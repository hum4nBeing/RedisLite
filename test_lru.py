#!/usr/bin/env python3
import socket
import os
import sys

HOST = '127.0.0.1'
PORT = 6379

if "REDISLITE_PASSWORD" not in os.environ:
    sys.exit("Error: REDISLITE_PASSWORD is not set in environment variables.")
PASSWORD = os.environ["REDISLITE_PASSWORD"]

def format_command(cmd, param="", val=""):
    req = f"{cmd} {len(param)}\r\n{param}\r\n"
    if val:
        req += f"{len(val)}\r\n{val}\r\n"
    return req.encode('utf-8')

def recv_line(sock):
    line = bytearray()
    while True:
        chunk = sock.recv(1)
        if not chunk:
            raise ConnectionError("Connection closed unexpectedly")
        line.extend(chunk)
        if line.endswith(b'\r\n'):
            return line[:-2].decode('utf-8')

def recv_response(sock):
    line = recv_line(sock)
    if line == '+OK' or line == '$-1' or line.startswith('-ERR'):
        return line
    if line.startswith('+'):
        length = int(line[1:])
        payload = bytearray()
        while len(payload) < length:
            chunk = sock.recv(length - len(payload))
            if not chunk:
                raise ConnectionError("Connection closed unexpectedly while reading payload")
            payload.extend(chunk)
        
        crlf = bytearray()
        while len(crlf) < 2:
            chunk = sock.recv(2 - len(crlf))
            if not chunk:
                raise ConnectionError("Connection closed unexpectedly while reading CRLF")
            crlf.extend(chunk)
            
        if crlf != b'\r\n':
            raise ValueError("Missing trailing CRLF in payload")
            
        return line + "\r\n" + payload.decode('utf-8')
    raise ValueError(f"Unknown response format: {line}")

def send_cmd(s, cmd, param="", val=""):
    s.sendall(format_command(cmd, param, val))
    return recv_response(s)

def run_test():
    with socket.create_connection((HOST, PORT), timeout=5) as s:
        auth_resp = send_cmd(s, "AUTH", PASSWORD)
        if auth_resp != '+OK':
            print(f"Auth failed: {auth_resp}")
            return

        print("\n--- Test 1: Overwrite ---")
        val20 = "A" * 18
        val30 = "B" * 28
        send_cmd(s, "SET", "k1", val20)
        send_cmd(s, "SET", "k1", val30)
        resp = send_cmd(s, "GET", "k1")
        if "BBBB" in resp:
            print("GET k1: FOUND 30 bytes correctly")
        else:
            print(f"GET k1 ERROR: {resp}")

        print("\n--- Test 2: Standard Eviction ---")
        send_cmd(s, "SET", "k2", val20)
        send_cmd(s, "SET", "k3", val20)
        send_cmd(s, "SET", "k4", val20)
        
        send_cmd(s, "SET", "k5", val20)
        
        resp = send_cmd(s, "GET", "k1")
        if resp == "$-1":
            print("GET k1: SUCCESS ($-1 returned, key evicted as expected)")
        else:
            print(f"GET k1: FAILED (Expected $-1, got {resp})")

        print("\n--- Test 3: Oversized Value Guard ---")
        val150 = "C" * 142
        resp = send_cmd(s, "SET", "huge_key", val150)
        if "-ERR Value exceeds entire dataset limit" in resp:
            print(f"SET huge_key: SUCCESS (Got expected error: {resp})")
        else:
            print(f"SET huge_key: FAILED (Expected dataset limit error, got: {resp})")

if __name__ == "__main__":
    run_test()
