using System;
using System.IO;
using System.Text;
using System.Threading;
public static class DelayedShowcaseExport {
    public static readonly ManualResetEventSlim Ready = new ManualResetEventSlim(false);
    public static readonly ManualResetEventSlim Release = new ManualResetEventSlim(false);
    public static Exception Failure;
    static void Write(FileStream stream, string text) {
        byte[] bytes = Encoding.UTF8.GetBytes(text);
        stream.Position = 0;
        stream.SetLength(0);
        stream.Write(bytes, 0, bytes.Length);
        stream.Flush();
    }
    public static Thread Start(string directory, bool complete) {
        return Start(directory, complete, false);
    }
    public static Thread Start(string directory, bool complete, bool holdOpen) {
        Ready.Reset();
        Release.Reset();
        Failure = null;
        var thread = new Thread(() => {
            try {
                // Like ShowcaseRooms' two ofstreams, retain both handles through the export.
                // Reopening WriteAllText between phases lets a polling reader deny the next write.
                using (var json = new FileStream(Path.Combine(directory, "showcase-lab.json"),
                                                FileMode.Create, FileAccess.Write, FileShare.ReadWrite))
                using (var markdown = new FileStream(Path.Combine(directory, "showcase-lab.md"),
                                                    FileMode.Create, FileAccess.Write, FileShare.ReadWrite)) {
                    Thread.Sleep(150); // Both files exist but are still empty.
                    Write(json, "{\"schema\":");
                    Write(markdown, "# Runtime\n");
                    Thread.Sleep(150);
                    if (complete) Write(json,
                        "{\"schema\":\"nexora.showcase.rooms.v1\",\"tour\":{\"step\":6,\"seconds\":210.028}}");
                    Ready.Set();
                    if (holdOpen && !Release.Wait(5000))
                        throw new TimeoutException("Writer close was not released.");
                }
            } catch (Exception error) {
                // Surface producer failures on the PowerShell owner instead of crashing its process.
                Failure = error;
            } finally {
                Ready.Set();
            }
        });
        thread.Start();
        return thread;
    }
}
