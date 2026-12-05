from http.server import HTTPServer, SimpleHTTPRequestHandler
import os

HOST = "0.0.0.0"
PORT = 8000

directory = os.path.dirname(os.path.abspath(__file__))

class OTAHandler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=directory, **kwargs)

server = HTTPServer((HOST, PORT), OTAHandler)

print(f"Serving: {directory}")
print(f"HTTP server running on http://{HOST}:{PORT}")

try:
    server.serve_forever()
except KeyboardInterrupt:
    print("\nStopping server...")
    server.server_close()