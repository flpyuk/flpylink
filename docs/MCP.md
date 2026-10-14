# Remmina Qt MCP / AI Agent integration

Remmina Qt provides two local automation interfaces:

- `remmina-qtctl`: command-line profile operations, one-shot SSH/SFTP work,
  and control of the **exact GUI SSH terminal tab** the user already has open.
- `remmina-qt-mcp`: an **MCP stdio** server that exposes the existing profile
  discovery and shared-GUI-session APIs to compatible AI clients.

There is **no network listener, API token, embedded web server or extra SSH
login**. The MCP server is launched as a local subprocess by your agent,
and it uses the current user's D-Bus session to find the Remmina Qt GUI.

## Agent workflows

```sh
remmina-qtctl help session   # full session lifecycle for an AI agent
remmina-qtctl help mcp       # MCP configuration/security notes
remmina-qtctl profile list
remmina-qtctl session list
remmina-qtctl session view <session-id>
remmina-qtctl session send <session-id> -- 'pwd'
remmina-qtctl session key <session-id> Enter
remmina-qtctl session view <session-id>
```

The `session_id` is ephemeral: **discover it again after tabs or Remmina Qt
restart**. A view returns the visible terminal screen, not its scrollback.
Sending text is literal and **does not implicitly press Enter**. Remote
effects only begin when a key such as Enter is sent.

For non-interactive work on a saved SSH profile, prefer
`remmina-qtctl exec <profile> -- <command>` instead. The MCP server's initial
scope is **saved-profile discovery and existing SSH GUI sessions**; it does
not offer arbitrary process execution, file transfer, RDP/VNC control or
credential lookup.

## MCP client configuration

For an MCP client that supports process-backed stdio servers, use the built
executable path (replace it with your installed path as appropriate):

```json
{
  "mcpServers": {
    "remmina-qt": {
      "command": "/path/to/Remmina/.run/remmina-build/remmina-qt-mcp"
    }
  }
}
```

Installed Linux packages put the executable alongside `remmina-qtctl`, under
the package's libexec directory (often `/usr/lib/remmina-qt/`). Always use
the **actual** executable path in the AI client's configuration. The AI
client must launch the process **as the same desktop user** and with access
to the GUI's **same D-Bus session bus**. No special Remmina Qt setting is
needed to enable the existing D-Bus service.

The implementation handles the common legacy MCP `initialize` /
`tools/list` / `tools/call` JSON-RPC lifecycle over newline-delimited
stdio. Client-specific MCP registration is still required; simply building
or launching the graphical app does not advertise the server to every agent.

## Available MCP tools

| Tool | Behavior |
| --- | --- |
| `profile_list` | Lists name, protocol and group; no saved secrets |
| `profile_show` | Basic non-secret profile metadata; opt into host/user with `details: true` |
| `session_list` | Lists existing GUI SSH tabs and their ephemeral IDs |
| `session_view` | Reads only the visible area of a selected terminal |
| `session_send` | Sends literal text to an existing terminal (does not press Enter) |
| `session_key` | Sends one supported key (e.g. `Enter`, `Ctrl+C`) |

`session_send` and `session_key` are **write-capable operations against
real remote systems**. Only register the MCP server with an AI client you
trust to control your authenticated terminals. These tools do not expose
passwords/passphrases via a dedicated API, but a shell can still read files
or run arbitrary commands with the privileges of the remote SSH user.

## SSH private-key passphrases

A public key does not have a password. The optional unlock passphrase
protects the **private key**. Under the SSH tab in the connection editor,
check **Remember private-key passphrase** and optionally enter a passphrase
to store it in KWallet / Secret Service. Leaving the field empty allows an
interactive Remmina Qt askpass prompt, which includes its own **Remember**
checkbox. You can uncheck the editor option and save to delete the stored
passphrase. The .remmina file stores only non-secret preferences/markers.

Askpass uses a Remmina Qt-owned, prominently titled, application-modal
password dialog with an explicit activation request. On Wayland, compositor
focus-stealing rules may prevent an unrelated process from forcibly taking
focus; Qt cannot override that security policy. System wallet **unlock**
dialogs, if required, are still owned by KWallet / Secret Service.

CLI/MCP automation remains **non-interactive for credentials**. Missing
secrets will never launch an askpass dialog in that mode.

## Testing

```sh
python3 qt/tests/mcp_stdio_test.py /path/to/remmina-qt-mcp
ctest --test-dir /path/to/build --output-on-failure -R remmina-mcp-stdio
```

The stdio smoke test checks negotiation, tool discovery, profile redaction,
error results and JSON-RPC behavior with a temporary isolated profile.
