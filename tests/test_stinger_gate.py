"""The stand-in model server the release checks use must itself be right: it has to catch every way an app
can add to what a person typed, and pass an app that adds nothing."""
import json
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.error
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import standin_model


class StandInModel(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.record = Path(self.folder.name) / "requests.jsonl"
        self.server, self.port = standin_model.serve(self.record)

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.folder.cleanup()

    def post(self, path, body):
        request = urllib.request.Request(f"http://127.0.0.1:{self.port}{path}", json.dumps(body).encode(), {"Content-Type": "application/json"})
        with urllib.request.urlopen(request, timeout=10) as answer:
            return answer.read().decode()

    def get(self, path):
        with urllib.request.urlopen(f"http://127.0.0.1:{self.port}{path}", timeout=10) as answer:
            return json.loads(answer.read())

    def test_it_lists_one_model_in_both_dialects(self):
        self.assertEqual([m["id"] for m in self.get("/v1/models")["data"]], ["standin"])
        self.assertEqual([m["name"] for m in self.get("/api/tags")["models"]], ["standin"])

    def test_words_passed_on_untouched_are_accepted_over_a_whole_conversation(self):
        first = json.loads(self.post("/v1/chat/completions", {"model": "standin", "messages": [{"role": "user", "content": "hello"}]}))
        said = first["choices"][0]["message"]["content"]
        self.assertEqual(said, "Stand-in answer 1: hello")
        self.post("/v1/chat/completions", {"model": "standin", "messages": [{"role": "user", "content": "hello"}, {"role": "assistant", "content": said}, {"role": "user", "content": "and again"}]})
        self.assertEqual(standin_model.added_words(self.record, ["hello", "and again"]), [])

    def test_tools_and_their_results_pass_only_when_the_person_switched_tools_on(self):
        self.post("/v1/chat/completions", {"tools": [{"type": "function", "function": {"name": "clock", "description": "Tells the time"}}],
                                           "messages": [{"role": "user", "content": "hello"}, {"role": "tool", "content": "12:00"}]})
        self.assertEqual(standin_model.added_words(self.record, ["hello"], tools_on=True), [])
        found = standin_model.added_words(self.record, ["hello"])
        self.assertEqual(len(found), 2, found)
        self.assertIn("'tools' offered although tools are off", found[0])
        self.assertIn("a 'tool' message the person did not write: 12:00", found[1])

    def test_answers_arrive_word_by_word_when_asked(self):
        stream = self.post("/v1/chat/completions", {"stream": True, "messages": [{"role": "user", "content": "one two"}]})
        parts = [json.loads(line[6:]) for line in stream.splitlines() if line.startswith("data: {")]
        self.assertEqual("".join(p["choices"][0]["delta"].get("content", "") for p in parts).strip(), "Stand-in answer 1: one two")
        self.assertTrue(stream.rstrip().endswith("data: [DONE]"))
        lines = [json.loads(line) for line in self.post("/api/chat", {"messages": [{"role": "user", "content": "one two"}]}).splitlines()]
        self.assertEqual("".join(p["message"]["content"] for p in lines).strip(), "Stand-in answer 1: one two")
        self.assertTrue(lines[-1]["done"])
        self.assertEqual(standin_model.added_words(self.record, ["one two"]), [])

    def test_hanging_up_in_the_middle_of_a_long_answer_is_written_down(self):
        import http.client
        link = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        link.request("POST", "/v1/chat/completions", json.dumps({"stream": True, "messages": [{"role": "user", "content": "please answer slowly"}]}), {"Content-Type": "application/json"})
        answer = link.getresponse()
        self.assertIn(b"word1", answer.read(500))
        answer.close()
        link.close()
        for _ in range(50):
            hung = [r for r in standin_model.requests(self.record) if r["method"] == "HUNG-UP"]
            if hung:
                break
            time.sleep(0.1)
        self.assertEqual(len(hung), 1)
        self.assertLess(hung[0]["body"]["after_lines"], 55)

    def test_a_system_message_is_caught(self):
        self.post("/v1/chat/completions", {"messages": [{"role": "system", "content": "You are Robo."}, {"role": "user", "content": "hello"}]})
        found = standin_model.added_words(self.record, ["hello"])
        self.assertEqual(len(found), 1)
        self.assertIn("'system' message the person did not write: You are Robo.", found[0])

    def test_a_note_slipped_into_the_persons_words_is_caught(self):
        self.post("/api/chat", {"stream": False, "messages": [{"role": "user", "content": "hello\n\n[System: be funny]"}]})
        self.assertIn("words were changed or added to", standin_model.added_words(self.record, ["hello"])[0])

    def test_an_extra_message_in_the_persons_name_is_caught(self):
        self.post("/api/chat", {"stream": False, "messages": [{"role": "user", "content": "My name is Sam."}, {"role": "user", "content": "hello"}]})
        self.assertIn("words were changed or added to", standin_model.added_words(self.record, ["hello"])[0])

    def test_text_in_a_side_field_is_caught(self):
        self.post("/api/chat", {"stream": False, "system": "Answer as a pirate.", "messages": [{"role": "user", "content": "hello"}]})
        self.assertIn("extra text in 'system': Answer as a pirate.", standin_model.added_words(self.record, ["hello"])[0])

    def test_a_rewritten_earlier_answer_is_caught(self):
        self.post("/v1/chat/completions", {"messages": [{"role": "user", "content": "hello"}, {"role": "assistant", "content": "I am Robo."}, {"role": "user", "content": "more"}]})
        self.assertIn("an earlier answer was changed", standin_model.added_words(self.record, ["hello", "more"])[0])

    def test_a_request_that_is_not_a_chat_is_refused_and_caught(self):
        with self.assertRaises(urllib.error.HTTPError) as refused:
            self.post("/completion", {"prompt": "You are Robo. hello"})
        refused.exception.close()
        found = standin_model.added_words(self.record, ["hello"])
        self.assertTrue(any("a request without messages" in f for f in found), found)

    def test_silence_is_not_a_pass(self):
        self.get("/v1/models")
        self.assertEqual(standin_model.added_words(self.record, ["hello"]), ["no chat request reached the model server"])

    def test_it_starts_as_a_program_and_says_where_it_listens(self):
        program = subprocess.Popen([sys.executable, "-I", str(Path(standin_model.__file__)), "--record", str(self.record)], stdout=subprocess.PIPE, text=True)
        try:
            ready = json.loads(program.stdout.readline())
            self.assertTrue(ready["ready"])
            with urllib.request.urlopen(ready["openai"] + "/models", timeout=10) as answer:
                self.assertEqual(json.loads(answer.read())["data"][0]["id"], "standin")
        finally:
            program.terminate()
            program.wait(10)
            program.stdout.close()


@unittest.skipUnless(shutil.which("cc"), "needs a C compiler")
class NetWatch(unittest.TestCase):
    """The watcher that proves a program reached for nothing beyond this computer."""

    @classmethod
    def setUpClass(cls):
        cls.folder = tempfile.TemporaryDirectory()
        cls.library = Path(cls.folder.name) / "netwatch.so"
        subprocess.run(["cc", "-shared", "-fPIC", "-O2", "-Wall", "-Werror", "-o", str(cls.library), str(Path(__file__).resolve().parent / "netwatch.c"), "-ldl"], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.folder.cleanup()

    def watched(self, code):
        log = Path(self.folder.name) / f"log-{self.id().rsplit('.', 1)[-1]}"
        done = subprocess.run([sys.executable, "-I", "-c", code], env={"PATH": "/usr/bin", "LD_PRELOAD": str(self.library), "NETWATCH_LOG": str(log)},
                              capture_output=True, text=True, timeout=30)
        self.assertEqual(done.returncode, 0, done.stderr)
        return [line.split(" ", 1)[1] for line in log.read_text().splitlines()] if log.exists() else []

    def test_talking_to_this_computer_is_not_written_down(self):
        seen = self.watched("import socket\n"
                            "server=socket.socket(); server.bind(('127.0.0.1',0)); server.listen(1)\n"
                            "client=socket.create_connection(('localhost', server.getsockname()[1]), timeout=5); client.close(); server.close()\n"
                            "six=socket.socket(socket.AF_INET6)\n"
                            "try: six.bind(('::1',0))\n"
                            "except OSError: pass\n"
                            "six.close()\n")
        self.assertEqual(seen, [])

    def test_reaching_another_computer_is_written_down(self):
        # 192.0.2.1 and 2001:db8::1 are addresses set aside for examples: nothing answers there.
        seen = self.watched("import socket\n"
                            "for family, where in ((socket.AF_INET, ('192.0.2.1', 443)), (socket.AF_INET6, ('2001:db8::1', 443))):\n"
                            "    s=socket.socket(family); s.setblocking(False)\n"
                            "    try: s.connect(where)\n"
                            "    except OSError: pass\n"
                            "    s.close()\n"
                            "u=socket.socket(socket.AF_INET, socket.SOCK_DGRAM)\n"
                            "try: u.sendto(b'x', ('192.0.2.1', 9))\n"
                            "except OSError: pass\n"
                            "u.close()\n")
        self.assertEqual(seen, ["connect 192.0.2.1:443", "connect [2001:db8::1]:443", "send 192.0.2.1:9"])

    def test_looking_up_a_name_is_written_down(self):
        seen = self.watched("import socket\n"
                            "try: socket.getaddrinfo('telemetry.example.invalid', 443)\n"
                            "except OSError: pass\n"
                            "socket.getaddrinfo('localhost', 80); socket.getaddrinfo('127.0.0.1', 80)\n")
        self.assertEqual(seen, ["lookup telemetry.example.invalid"])

    def test_a_port_opened_to_other_computers_is_written_down(self):
        seen = self.watched("import socket\n"
                            "s=socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(('0.0.0.0', 47999)); s.close()\n"
                            "t=socket.socket(); t.bind(('0.0.0.0', 0)); t.close()\n")
        self.assertEqual(seen, ["listen 0.0.0.0:47999"])


if __name__ == "__main__":
    unittest.main()
