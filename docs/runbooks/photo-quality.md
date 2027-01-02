# Clean photos and speed on a real graphics card

**You need:** any Windows PC with its normal graphics card. **Time:** 15 minutes. Best on your largest screen.

**What this checks:** large photos look clean when they are shown small, and moving them and stepping through them stays smooth. The test machines draw without a graphics card, so the speed can only be measured on a PC like yours.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md). The build must contain VIEW-05-07.

## Set up (3 minutes)

1. Open the Start menu, type `PowerShell` and open **Windows PowerShell**.
2. Copy the block, paste it into the window and press **Enter**. It makes six pictures of 45 megapixels in `C:\GlancelotTest\rings`, about 1 GB at most.
3. Wait for "Done." Leave the window open.

```powershell
$rings = 'C:\GlancelotTest\rings'
if (Test-Path $rings) { Write-Host "$rings already exists. Delete that folder first, then paste this again." } else {
    New-Item -ItemType Directory -Path $rings | Out-Null
    Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices;
public static class Rings { public static void Save(string file, int number) {
    const int w = 8192, h = 5464;
    using (var image = new Bitmap(w, h, PixelFormat.Format24bppRgb)) {
        var data = image.LockBits(new Rectangle(0, 0, w, h), ImageLockMode.WriteOnly, image.PixelFormat);
        var row = new byte[data.Stride];
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                double dx = x - w / 2, dy = y - h / 2;
                byte v = (byte)(127.5 + 127.5 * Math.Cos(Math.PI * (dx * dx + dy * dy) / w + number));
                row[x * 3] = v; row[x * 3 + 1] = v; row[x * 3 + 2] = v;
            }
            Marshal.Copy(row, 0, new IntPtr(data.Scan0.ToInt64() + (long)y * data.Stride), data.Stride);
        }
        image.UnlockBits(data); image.Save(file, ImageFormat.Png);
    } } }
'@
    foreach ($n in 1..6) { [Rings]::Save("$rings\rings-$n.png", $n) }
    Write-Host 'Done.'
}
```

4. Copy this second block, paste it into the same window and press **Enter**. The first line is where the installer puts Glancelot. If you use a test build from **Test Glancelot.cmd**, write its `dist\Glancelot\bin\glancelot.exe` there. The block only makes the command `Test-Speed` for this window.

```powershell
$exe = "$env:LOCALAPPDATA\Programs\Glancelot\bin\glancelot.exe"
function Test-Speed([string]$Name) {
    $report = "C:\GlancelotTest\speed-$Name.json"
    $before = $env:GLANCELOT_CONFIG_DIR; $env:GLANCELOT_CONFIG_DIR = 'C:\GlancelotTest\speed-settings'
    try { Start-Process $exe -Wait -ArgumentList '--no-resume', "--perf-report=$report", 'C:\GlancelotTest\rings\rings-1.png' }
    finally { $env:GLANCELOT_CONFIG_DIR = $before }
    $spans = (Get-Content $report -Raw | ConvertFrom-Json).spans
    $shown = @($spans | Where-Object stage -eq 'present' | Sort-Object start_ns)
    $sent = @($spans | Where-Object stage -eq 'upload')
    $gaps = @(for ($i = 1; $i -lt $shown.Count; $i++) { $gap = ($shown[$i].start_ns - $shown[$i - 1].start_ns) / 1e6; if ($gap -lt 250) { $gap } })
    function At($values, $part) { $sorted = @($values | Sort-Object); if ($sorted.Count) { '{0:n1}' -f $sorted[[math]::Min($sorted.Count - 1, [int][math]::Floor($sorted.Count * $part))] } else { 'none' } }
    "$Name | gaps: $($gaps.Count), usual $(At $gaps 0.5) ms, slow $(At $gaps 0.95) ms | photo to the graphics card: usual $(At ($sent | ForEach-Object { ($_.end_ns - $_.start_ns) / 1e6 }) 0.5) ms, slow $(At ($sent | ForEach-Object { ($_.end_ns - $_.start_ns) / 1e6 }) 0.95) ms"
}
```

`Test-Speed` opens Glancelot with the first picture and waits. When you close Glancelot, it prints one line from the app's own report. "Gaps" are the times between two frames while you move the photo: a graphics card that can't keep up shows there.

## 1. A large photo looks clean

**List A** (you).

1. Type `Test-Speed look` and press **Enter**.
2. Maximize the Glancelot window and click the picture once.
3. Press **F** (Fit image).

**You should see:** rings in the middle that fade to an even grey towards the left and right. Other, fainter sets of rings or a grid of dots in the grey part are a fail.

4. Press **-** once.
5. Hold the left mouse button and move the picture slowly.

**You should see:** the grey part stays calm. It doesn't flicker or crawl.

6. Close Glancelot.

## 2. Moving a small photo is smooth

**List A** (you).

1. Type `Test-Speed small` and press **Enter**. Maximize the window and click the picture once.
2. Press **F**, then **-** once.
3. Hold the left mouse button and move the picture in circles for ten seconds without stopping. Close Glancelot.
4. Type `Test-Speed actual` and press **Enter**. Maximize the window and click the picture once.
5. Press **Ctrl+1** (Actual size), move the picture in the same way for ten seconds, and close Glancelot.

**You should see:** two lines with at least 200 gaps each. The "slow" gap of `small` is at most 5 ms above the one of `actual`, and at most 34 ms on a 60 Hz screen. By eye, both move equally smoothly.

## 3. Stepping isn't slower

**List A** (you).

1. Type `Test-Speed step` and press **Enter**. Maximize the window and click the picture once.
2. Press **Right** five times. Wait each time until the next rings are there. Then press **Left** five times.

**You should see:** each picture is clean when it appears. It doesn't show coarse first and clean a moment later.

3. Close Glancelot and write down the line.

## 4. Smooth or exact pixels

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Type `Test-Speed switch` and press **Enter**. Click the picture once and press **Ctrl+1**, then **+** until the button at the bottom shows 400% or more.
2. Press **E**, and **E** again.

**You should see:** sharp squares, then a smooth picture, both at once and with a short message. The position doesn't change.

3. Press **E** once more, close Glancelot and run `Test-Speed switch` again. Zoom in as before.

**You should see:** the sharp squares are still on.

## Clean up

Going on with [Smoothness at 60 and 144 Hz](frame-pacing.md)? Clean up after that one.

Delete `C:\GlancelotTest\rings`, `C:\GlancelotTest\speed-settings` and the four `speed-….json` files. Check the names first.

## Results

Write the graphics card and the size and rate of the screen in the first row.

| Check | Date | Build | Result | What you saw (with the printed line) | Finding ID |
| --- | --- | --- | --- | --- | --- |
| Graphics card, screen | | | | | |
| 1. A large photo looks clean | | | | | |
| 2. Moving a small photo is smooth | | | | | |
| 3. Stepping isn't slower | | | | | |
| 4. Smooth or exact pixels | | | | | |
