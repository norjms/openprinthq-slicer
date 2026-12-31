"""Talks to the running app's own automation server, for the checks here. `srv` is what the app wrote to mcp/server.json."""
import json, urllib.request

srv, sid, count = {}, None, 0


def rpc(method, params=None, notify=False):
    global sid, count
    count += 1
    body = {"jsonrpc": "2.0", "method": method, "params": params or {}}
    if not notify:
        body["id"] = count
    headers = {"Content-Type": "application/json", "Accept": "application/json, text/event-stream", "Authorization": "Bearer " + srv["token"]}
    if sid:
        headers["Mcp-Session-Id"] = sid
    with urllib.request.urlopen(urllib.request.Request(srv["url"], json.dumps(body).encode(), headers), timeout=320) as answer:
        sid = answer.headers.get("Mcp-Session-Id") or sid
        text = answer.read().decode()
    if notify:
        return None
    if text.startswith(("event:", "data:")) or "\ndata:" in text:
        text = [line[5:] for line in text.splitlines() if line.startswith("data:")][-1]
    return json.loads(text)


def start():
    rpc("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "check", "version": "1"}})
    rpc("notifications/initialized", notify=True)


def call(tool, **args):
    answer = rpc("tools/call", {"name": tool, "arguments": args})
    if "error" in answer:
        return {"ERROR": answer["error"]}
    result = answer["result"]
    value = result.get("structuredContent")
    if value is None:
        value = "".join(part.get("text", "") for part in result["content"])
    if isinstance(value, str):
        try:
            value = json.loads(value)
        except ValueError:
            pass
    return {"ERROR": value} if result.get("isError") else value
