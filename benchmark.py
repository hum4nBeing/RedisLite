#!/usr/bin/env python3
import socket
import threading
import time
import os
import sys

HOST = '127.0.0.1'
PORT = 6379

if "REDISLITE_PASSWORD" not in os.environ:
    sys.exit("Error: REDISLITE_PASSWORD is not set in environment variables.")
PASSWORD = os.environ["REDISLITE_PASSWORD"]

TOTAL_REQUESTS = 10000
CONCURRENCY = 50

successful_requests = 0
failed_requests = 0
latencies = []
lock = threading.Lock()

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

def worker(iterations):
    global successful_requests, failed_requests
    completed = 0
    try:
        with socket.create_connection((HOST, PORT), timeout=15) as s:
            s.sendall(format_command("AUTH", PASSWORD))
            auth_resp = recv_response(s)
            if auth_resp != '+OK':
                with lock:
                    failed_requests += (iterations * 2)
                return

            for i in range(iterations):
                key = f"bench_key_{threading.get_ident()}_{i}"
                val = f"bench_val_data_payload_{i}"
                
                start_time = time.perf_counter()
                s.sendall(format_command("SET", key, val))
                set_resp = recv_response(s)
                set_time = time.perf_counter()
                
                get_start_time = time.perf_counter()
                s.sendall(format_command("GET", key))
                get_resp = recv_response(s)
                get_time = time.perf_counter()
                
                with lock:
                    if set_resp == '+OK':
                        successful_requests += 1
                        latencies.append(set_time - start_time)
                    else:
                        failed_requests += 1
                        
                    if get_resp.startswith('+'):
                        successful_requests += 1
                        latencies.append(get_time - get_start_time)
                    else:
                        failed_requests += 1
                completed += 1
                        
    except Exception:
        with lock:
            failed_requests += ((iterations - completed) * 2)

def main():
    print(f"Starting Redis-Lite benchmark against {HOST}:{PORT}")
    print(f"Total requests target: {TOTAL_REQUESTS} (SET/GET)")
    print(f"Concurrency level: {CONCURRENCY}")
    
    total_iterations = TOTAL_REQUESTS // 2
    base_iterations = total_iterations // CONCURRENCY
    remainder = total_iterations % CONCURRENCY
    
    start_time = time.time()
    threads = []
    
    for i in range(CONCURRENCY):
        iters = base_iterations + (1 if i < remainder else 0)
        t = threading.Thread(target=worker, args=(iters,))
        threads.append(t)
        t.start()
        
    for t in threads:
        t.join()
        
    end_time = time.time()
    
    total_time = end_time - start_time
    total_ops = successful_requests + failed_requests
    throughput = total_ops / total_time if total_time > 0 else 0
    avg_latency = (sum(latencies) / len(latencies)) * 1000 if latencies else 0

    print("\n--- Benchmark Results ---")
    print(f"Execution time : {total_time:.4f} seconds")
    print(f"Total ops      : {total_ops}")
    print(f"Successful     : {successful_requests}")
    print(f"Failed         : {failed_requests}")
    print(f"Throughput     : {throughput:.2f} ops/sec")
    print(f"Avg Latency    : {avg_latency:.2f} ms")

if __name__ == "__main__":
    main()
