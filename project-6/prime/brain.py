"""The brain: one long-running Codex conversation through `codex app-server` (JSON-RPC over
stdio). It starts with robot-prime and ends with it. robot-prime's own functions are offered
to Codex as tools (Codex calls them; we answer with text or pictures)."""
import json
import queue
import subprocess
import threading
import time


class Brain:
    def __init__(self, cfg, tools, on_delta, on_reply, on_event, log):
        """tools: {name: (description, input_schema, fn(args) -> [content items])}"""
        self.cfg, self.tools = cfg, tools
        self.on_delta, self.on_reply, self.on_event, self.log = on_delta, on_reply, on_event, log
        self.proc = None
        self.thread_id = None
        self.status = "starting"
        self.busy = False
        self.inbox = queue.Queue()
        self._id = 0
        self._pending = {}
        self._wlock = threading.Lock()
        self._turn_done = threading.Event()

    # ------------------------------------------------------------------ JSON-RPC plumbing
    def _send(self, msg):
        with self._wlock:
            self.proc.stdin.write(json.dumps(msg) + "\n")
            self.proc.stdin.flush()

    def _request(self, method, params, timeout=60):
        self._id += 1
        i = self._id
        slot = [threading.Event(), None]
        self._pending[i] = slot
        self._send({"jsonrpc": "2.0", "id": i, "method": method, "params": params})
        if not slot[0].wait(timeout):
            raise TimeoutError(method)
        msg = self._pending.pop(i)[1]
        if "error" in msg:
            raise RuntimeError(f"{method}: {msg['error'].get('message')}")
        return msg["result"]

    def _reader(self):
        for line in self.proc.stdout:
            try:
                m = json.loads(line)
            except ValueError:
                continue
            if "id" in m and "method" not in m:
                slot = self._pending.get(m["id"])
                if slot:
                    slot[1] = m
                    slot[0].set()
            elif "id" in m:
                threading.Thread(target=self._server_request, args=(m,), daemon=True).start()
            else:
                self._notification(m.get("method"), m.get("params") or {})
        self.status = "Codex stopped"
        self.log("Codex app-server exited")
        self._turn_done.set()

    def _server_request(self, m):
        method, p = m["method"], m.get("params") or {}
        if method == "item/tool/call":
            name = p.get("tool")
            self.on_event("tool", f"{name}({json.dumps(p.get('arguments') or {})})")
            try:
                items = self.tools[name][2](p.get("arguments") or {})
                # Pictures in a tool result don't reach the model (Codex 0.174 passes only
                # text), so attach them to the running turn as user input instead.
                images = [i for i in items if i["type"] == "inputImage"]
                if images:
                    items = [i for i in items if i["type"] != "inputImage"]
                    note = " ".join(i["text"] for i in items if i["type"] == "inputText")
                    self._request("turn/steer", {
                        "threadId": p["threadId"], "expectedTurnId": p["turnId"],
                        "input": [{"type": "text", "text": f"[from the {name} tool] {note}"}] +
                                 [{"type": "image", "url": i["imageUrl"]} for i in images]})
                    items.append({"type": "inputText", "text": "The picture is attached to the conversation as the next message."})
                result = {"success": True, "contentItems": items}
            except Exception as e:  # report tool failures to the model, not crash
                result = {"success": False, "errorMessage": f"{type(e).__name__}: {e}"}
            self._send({"jsonrpc": "2.0", "id": m["id"], "result": result})
        else:  # approvals etc.: robot-prime never approves anything
            self._send({"jsonrpc": "2.0", "id": m["id"], "result": {"decision": "decline"}})

    def _notification(self, method, p):
        if method == "item/agentMessage/delta":
            self.on_delta(p.get("delta", ""))
        elif method == "item/completed":
            item = p.get("item") or {}
            if item.get("type") == "agentMessage":
                self.on_reply(item.get("text", ""))
        elif method == "turn/completed":
            self._turn_done.set()
        elif method == "error":
            self.on_event("error", json.dumps(p)[:300])

    # ------------------------------------------------------------------ lifecycle
    def start(self):
        cmd = ["codex", "app-server"]
        self.proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.DEVNULL, text=True, bufsize=1,
                                     cwd=self.cfg["workdir"])
        threading.Thread(target=self._reader, daemon=True).start()
        self._request("initialize", {"clientInfo": {"name": "robot-prime", "version": "0.1"},
                                     "capabilities": {"experimentalApi": True}})
        self._send({"jsonrpc": "2.0", "method": "initialized"})
        specs = [{"type": "function", "name": n, "description": d, "inputSchema": s}
                 for n, (d, s, _) in self.tools.items()]
        params = {"model": self.cfg["model"], "ephemeral": True, "sandbox": "read-only",
                  "approvalPolicy": "never", "cwd": self.cfg["workdir"],
                  "developerInstructions": self.cfg["instructions"], "dynamicTools": specs}
        if self.cfg.get("effort"):
            params["config"] = {"model_reasoning_effort": self.cfg["effort"]}
        r = self._request("thread/start", params)
        self.thread_id = r["thread"]["id"]
        self.status = f"ready ({self.cfg['model']})"
        self.log(f"Codex session started: {self.cfg['model']}")

    def stop(self):
        if self.proc:
            self.proc.terminate()
            try:
                self.proc.wait(5)
            except subprocess.TimeoutExpired:
                self.proc.kill()

    def ask(self, text, source):
        self.inbox.put((text, source))

    def run(self, stop):
        try:
            self.start()
        except Exception as e:
            self.status = f"Codex failed to start: {e}"
            self.log(self.status)
            return
        while not stop.is_set():
            try:
                text, source = self.inbox.get(timeout=0.3)
            except queue.Empty:
                continue
            # The time goes in as background context, not in the message text: when it was
            # in the text the model read it back out loud.
            now = time.strftime("%A %Y-%m-%d %H:%M:%S")
            self.busy = True
            self.status = "thinking"
            self._turn_done.clear()
            t = time.time()
            try:
                self._request("turn/start", {
                    "threadId": self.thread_id,
                    "input": [{"type": "text", "text": text}],
                    "additionalContext": {"robot-prime-clock": {
                        "kind": "application", "value": f"Local time now: {now}."}}})
                self._turn_done.wait(300)
            except Exception as e:
                self.on_event("error", str(e))
            self.busy = False
            self.status = f"ready ({self.cfg['model']}), last reply {time.time() - t:.1f} s"
