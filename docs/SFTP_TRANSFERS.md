# SFTP and FTP file transfers

[Documentation](README.md) / File transfers

[Upload a folder](#upload-a-folder) · [Move and copy](#copy-and-move-on-the-server) · [Parallel downloads](#parallel-sftp-downloads) · [Resume](#resume-an-interrupted-download)

Open an SFTP or FTP profile, or choose **同屏** (Split view) in an SSH session to browse files beside the terminal. Wait for the target directory to load before starting a transfer.

| Task | In the file browser |
| --- | --- |
| Upload files | Choose **上传** (Upload) or drag local files into the current directory. Drop on a highlighted folder to upload there. |
| Download a local copy | Select files or folders, right-click and choose **下载到…** (Download to). Dragging files out of the browser is disabled. |
| Edit a text file | Select it and press **F4**. Use **Ctrl+Shift+D** to compare the draft with the last synchronized copy before uploading. |
| Open in another application | Double-click a file to open a local cached copy. On returning to FlpyLink, review any edits before uploading them. |
| Check progress | Expand **手动队列** (Manual queue) at the bottom. Select a job to pause, resume or stop it when available. Collapsing the queue keeps transfers running. |

Manual transfers leave AI permissions unchanged. [MCP file operations](MCP.md#flpylink-file-tabs) use the tab’s approved folders and show directory jobs separately.

## Upload a folder

Open the arrow next to **上传**. For a local folder named `site` containing `index.html`, the two folder actions produce different paths.

| Action | Result in a remote directory named `www` |
| --- | --- |
| **上传整个文件夹…** (Upload whole folder) | `www/site/index.html` |
| **预览并上传目录内容…** (Preview and upload contents) | `www/index.html` |

For a reviewed merge, wait for other jobs in the tab to finish. Choose **预览并上传目录内容…** and select a readable local folder. The preview rejects hidden folders, symbolic links, your home directory itself and the filesystem root.

1. Check the source, destination and planned changes. The preview excludes hidden entries, preserves empty folders and leaves unrelated remote files in place. Searching filters the display only. The upload uses the full plan.
2. Keep existing files by default or enable **覆盖** (Overwrite) for the listed conflicts. Overwrite requires remote size and modification time information.
3. Choose **开始上传** (Start upload) or **上传并覆盖** (Upload and overwrite). FlpyLink checks the plan again before writing. If it detects a change, select **重新核对** (Review again).

> [!NOTE]
> The review checks paths, types, sizes and timestamps. It does not lock the server or compare file contents. **停止上传** (Stop upload) leaves completed changes in place.

## Copy and move on the server

Select the items, press **Ctrl+X** to move or **Ctrl+C** to copy, navigate to the destination in the same tab, then press **Ctrl+V**.

- **SFTP move** uses a remote rename through KIO on the same endpoint.
- **SFTP copy** first asks the server to run `cp -a` over SSH. A top-level name conflict stops the copy. If the server cannot run the command, FlpyLink may offer a KIO fallback that can download and re-upload the data through your computer. Choose **No** to decline.
- **FTP copy** uses KIO directly. The SSH copy command applies only to SFTP.

## Parallel SFTP downloads

**并行下载** (Parallel download) is enabled by default in the SFTP footer. For one manually selected file, FlpyLink uses `lftp` to fetch several ranges over separate SSH connections. Clear the checkbox to use ordinary KIO downloads. The setting has no effect on FTP or AI batch transfers.

Folders, multiple selections, profiles using SSH tunnels and files of unknown size use KIO. FlpyLink also falls back to KIO when `lftp` is missing or the parallel backend fails before transferring data.

If a password works in the browser but the parallel downloader asks again, KIO may have cached it only for that session. The separate SSH connections need a password available through the desktop wallet. **Cancel** the password prompt to continue with KIO.

> [!WARNING]
> Confirming replacement of an existing local file deletes it before the parallel download starts. Choose a different destination folder to keep your old copy until verification completes.

### Connection limits

The default maximum is eight connections. The internal setting `sftp/parallelConnections` accepts values from 2 to 16. FlpyLink limits the requested number by file size.

| Remote size | Connections requested |
| --- | --- |
| Below 64 MiB | 2 |
| 64 MiB to under 512 MiB | Up to 4 |
| 512 MiB or more | Configured maximum |

## Resume an interrupted download

Start the same parallel download again and select the original local destination folder. Keep the partial file and its two companion files together. For example, an interrupted download of `backup.7z` may leave these files.

```text
backup.7z.remmina-part-4f16c31f0a92
backup.7z.remmina-part-4f16c31f0a92.lftp-pget-status
backup.7z.remmina-part-4f16c31f0a92.remmina.json
```

**安全续传** (Resume) is available when the partial data and `lftp` state exist and the metadata matches the remote URL, size and modification time. **重新下载** (Restart) discards that partial transfer and starts from zero. If the state is incomplete or inconsistent, FlpyLink refuses to append. You can cancel or confirm deletion of the unusable state.

### Completion verification

After `lftp` finishes, FlpyLink checks that the remote size and modification time are unchanged and that the local byte count matches. It then tries to compute SHA-256 locally and on the remote host over SSH.

- If both hashes are available, they must match.
- If either hash is unavailable, the status reports that verification used size and modification time.
- A failed check leaves the partial file separate. A successful check renames it to the final name and removes the companion files. If a new file appeared at the destination during transfer, FlpyLink refuses to replace it.

For key authentication and host verification, see [SFTP credentials](SECURITY.md#sftp).
