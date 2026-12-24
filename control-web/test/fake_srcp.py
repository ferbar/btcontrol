# Minimaler SRCP-Server für die Tests: grüsst, antwortet auf jede Zeile mit "200 OK". Port 4303 (btserver -s localhost:4303)
import socket, threading
s=socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR,1); s.bind(('127.0.0.1',4303)); s.listen(5)
def h(c):
    c.sendall(b"SRCP 0.8.4; fake\n")
    while True:
        d=c.recv(4096)
        if not d: break
        for _ in d.split(b"\n")[:-1]:
            c.sendall(b"1.000 200 OK\n")
while True:
    c,_=s.accept(); threading.Thread(target=h,args=(c,),daemon=True).start()
