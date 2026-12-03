import io
import json
import threading
import unittest
import urllib.error
import urllib.request
from http.server import ThreadingHTTPServer
from types import SimpleNamespace

import advanced_pc_control as gateway


class RequestBodyTests(unittest.TestCase):
    def parse(self, payload, length=None):
        return gateway.parse_body(SimpleNamespace(
            headers={'Content-Length': str(len(payload) if length is None else length)},
            rfile=io.BytesIO(payload),
        ))

    def test_valid_and_empty_objects(self):
        self.assertEqual({'id': 1, 'state': False}, self.parse(b'{"id":1,"state":false}'))
        self.assertEqual({}, self.parse(b''))

    def test_non_object_json_is_rejected(self):
        for payload in [b'[]', b'null', b'"text"', b'1', b'true']:
            with self.subTest(payload=payload), self.assertRaises(ValueError):
                self.parse(payload)

    def test_invalid_size_encoding_and_incomplete_body(self):
        for payload, length in [(b'{}', -1), (b'{}', 1048577), (b'{}', 'bad'),
                                (b'{}', 3), (b'\xff', 1), (b'{', 1)]:
            with self.subTest(payload=payload, length=length), self.assertRaises(ValueError):
                self.parse(payload, length)

    def test_invalid_objects_return_http_400(self):
        server = ThreadingHTTPServer(('127.0.0.1', 0), gateway.Handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            for value in [[], None, 'text', 1, True]:
                with self.subTest(value=value):
                    request = urllib.request.Request(
                        f'http://127.0.0.1:{server.server_address[1]}/api/device',
                        data=json.dumps(value).encode(),
                        headers={'Content-Type': 'application/json'}, method='POST',
                    )
                    with self.assertRaises(urllib.error.HTTPError) as caught:
                        urllib.request.urlopen(request, timeout=3)
                    with caught.exception as response:
                        self.assertEqual(400, response.code)
                        self.assertFalse(json.loads(response.read())['ok'])
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=3)


if __name__ == '__main__':
    unittest.main()
