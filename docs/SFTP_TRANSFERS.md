# SFTP Transfer Guide

Remmina Qt uses two download paths in the native SFTP browser:

- **Parallel SFTP Download** for one selected regular file when `lftp` is available.
- **KIO SFTP** for directories, multiple selections, and fallback cases.

The parallel path is designed for large files and high-latency links while keeping incomplete data visibly separate from completed files.

## Parallel connection policy

The default maximum is 8 SFTP connections and the hard limit is 16.
The GUI reduces concurrency for smaller files:

- below 64 MiB: 2 connections;
- 64 MiB to below 512 MiB: up to 4 connections;
- 512 MiB and above: the configured value, 8 by default.

The internal setting key is `sftp/parallelConnections`.
If `lftp` is unavailable, Remmina Qt falls back to the ordinary KIO SFTP path.

## Incomplete files are never presented as complete

A parallel download writes to a fingerprinted temporary path such as:

```text
backup.7z.remmina-part-4f16c31f0a92
```

The final destination name is created only after post-download validation succeeds.

## Conservative resume policy

Resume is allowed only when all of the following are present and consistent:

- the partial data file;
- lftp's `.lftp-pget-status` state;
- Remmina Qt's `.remmina.json` metadata;
- the same remote URL identity;
- the same remote file size;
- the same remote modification time.

If any of these checks fail, Remmina Qt refuses to append to the old partial file.
The user can discard the untrusted state and restart from byte zero instead.

This policy intentionally prefers re-downloading data over guessing whether an old partial file is compatible with the current remote file.

## Completion verification

After lftp reports success, Remmina Qt:

1. stats the remote file again and confirms size and modification time did not change during the transfer;
2. confirms the local partial file size equals the expected remote size;
3. computes a local SHA-256 when `sha256sum` is available;
4. asks the remote host to compute SHA-256 over SSH when possible;
5. requires the two hashes to match when both are available;
6. renames the verified temporary file to the requested final name.
