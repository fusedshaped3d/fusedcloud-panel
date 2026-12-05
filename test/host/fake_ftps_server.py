"""Fake Bambu printer storage: implicit FTPS on a port, TLS 1.2, and like the
real printer (vsftpd require_ssl_reuse) it refuses data connections that do
not resume the control channel's TLS session."""
import os, socket, ssl, sys, threading, time

ROOT, PORT, CERT, KEY = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain(CERT, KEY)
ctx.maximum_version = ssl.TLSVersion.TLSv1_2
stats = {"reused": 0, "refused": 0}

def handle(raw):
    c = ctx.wrap_socket(raw, server_side=True)
    f = c.makefile("rb")
    send = lambda s: c.sendall((s + "\r\n").encode())
    send("220 Welcome to the fake printer")
    cwd, rest, pasv = "/", 0, None
    authed = False
    while True:
        line = f.readline()
        if not line:
            break
        cmd, _, arg = line.decode().strip().partition(" ")
        cmd = cmd.upper()
        if cmd == "USER": send("331 Password required")
        elif cmd == "PASS":
            authed = arg == "12345678"
            send("230 Login successful" if authed else "530 Login incorrect")
        elif not authed: send("530 Please login")
        elif cmd in ("PBSZ", "PROT", "TYPE"): send("200 OK")
        elif cmd == "CWD":
            p = os.path.join(ROOT, arg.lstrip("/"))
            if os.path.isdir(p): cwd = "/" + arg.strip("/"); send("250 Directory changed")
            else: send("550 Failed to change directory")
        elif cmd == "PASV":
            pasv = socket.socket(); pasv.bind(("127.0.0.1", 0)); pasv.listen(1)
            port = pasv.getsockname()[1]
            send("227 Entering Passive Mode (127,0,0,1,%d,%d)." % (port >> 8, port & 255))
        elif cmd == "SIZE":
            p = os.path.join(ROOT, arg.lstrip("/"))
            send("213 %d" % os.path.getsize(p)) if os.path.isfile(p) else send("550 No such file")
        elif cmd == "REST": rest = int(arg); send("350 Restart position accepted")
        elif cmd in ("LIST", "RETR"):
            conn, _ = pasv.accept(); pasv.close()
            send("150 Here comes the data")
            d = ctx.wrap_socket(conn, server_side=True)
            if not d.session_reused:
                stats["refused"] += 1
                d.close(); send("522 SSL connection failed: session reuse required"); continue
            stats["reused"] += 1
            try:
                if cmd == "LIST":
                    base = os.path.join(ROOT, cwd.lstrip("/"))
                    out = []
                    for n in sorted(os.listdir(base)):
                        st = os.stat(os.path.join(base, n))
                        perm = "drwxr-xr-x" if os.path.isdir(os.path.join(base, n)) else "-rw-r--r--"
                        out.append("%s 1 root root %d %s %s" % (perm, st.st_size, time.strftime("%b %d %H:%M", time.localtime(st.st_mtime)), n))
                    d.sendall(("\r\n".join(out) + "\r\n").encode())
                else:
                    with open(os.path.join(ROOT, arg.lstrip("/")), "rb") as fh:
                        fh.seek(rest); rest = 0
                        while True:
                            chunk = fh.read(8192)
                            if not chunk: break
                            d.sendall(chunk)
                d.unwrap() if False else None
                try:
                    d.settimeout(3); d = d.unwrap()   # clean close_notify keeps the session resumable
                except (ssl.SSLError, OSError):
                    pass
                d.close(); send("226 Transfer complete")
            except (BrokenPipeError, ConnectionResetError, ssl.SSLError, OSError):
                send("426 Transfer aborted")
        elif cmd == "DELE":
            os.remove(os.path.join(ROOT, arg.lstrip("/"))); send("250 Deleted")
        elif cmd == "QUIT": send("221 Bye"); break
        else: send("502 Not implemented")
    c.close()

srv = socket.socket(); srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", PORT)); srv.listen(5)
print("ready", flush=True)
while True:
    s, _ = srv.accept()
    threading.Thread(target=handle, args=(s,), daemon=True).start()
