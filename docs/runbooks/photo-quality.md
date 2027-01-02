# Clean photos and speed on a real graphics card

**You need:** any Windows PC with its normal graphics card. **Time:** about 10 minutes for list A (checks 1 and 2), 3 for check 4. Best on your largest screen.

**What this checks:** large photos look clean when they are shown small, and moving them and stepping through them stays smooth. The test machines draw without a graphics card, so the speed can only be measured on a PC like yours.

**Nothing here has been tried on real hardware yet.** First do "Prepare once" in the [README](README.md). The build must contain VIEW-05-07.

## Set up (2 minutes)

1. Open Windows **Settings > System > Display > Advanced display**. Write down the refresh rate, then choose the highest one.
2. Use the PowerShell window in which you made the test files. Is it closed? Open the Start menu, type `PowerShell` and open **Windows PowerShell**.
3. Copy the block, paste it into the window and press **Enter**. It only makes the command `Test-Speed` for this window; when you open a new window, paste it again. The first line is where the installer puts Glancelot.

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

**List A** (you). The same run also measures check 2.

1. Type `Test-Speed small` and press **Enter**.
2. Maximize the Glancelot window and click the picture once.
3. Press **F** (Fit image). Look at the picture without moving it.

**You should see:** rings in the middle that fade to an even grey towards the left and right. Other, fainter sets of rings or a grid of dots in the grey part are a fail.

4. Press **-** once.
5. Hold the left mouse button and move the picture in even circles for ten seconds without stopping. Watch the grey part.

**You should see:** the grey part stays calm. It doesn't flicker or crawl.

6. Close Glancelot. PowerShell prints a line that begins with `small`.

## 2. Moving a small photo is smooth

**List A** (you).

1. Type `Test-Speed actual` and press **Enter**. Maximize the window and click the picture once.
2. Press **Ctrl+1** (Actual size), and move the picture in even circles for ten seconds without stopping.
3. Close Glancelot. Write down both lines, `small` and `actual`.

**You should see:** two lines with at least 200 gaps each. The "slow" gap of `small` is at most 5 ms above the one of `actual`, and at most 34 ms on a 60 Hz screen. By eye, both move equally smoothly.

There is no check 3: an automated test shows that the first picture after a step is already the clean one.

## 4. Smooth or exact pixels

**List B** (an agent: [BY-AGENT.md](BY-AGENT.md)).

1. Type `Test-Speed switch` and press **Enter**. Click the picture once and press **Ctrl+1**, then **+** until the button at the bottom shows 400% or more.
2. Press **E**, and **E** again.

**You should see:** sharp squares, then a smooth picture, both at once and with a short message. The position doesn't change.

3. Press **E** once more, close Glancelot and run `Test-Speed switch` again. Zoom in as before.

**You should see:** the sharp squares are still on.

## Clean up

Going on with [Smoothness at 60 and 144 Hz](frame-pacing.md)? Clean up after that one.

Set the refresh rate back to what you wrote down. The test files go at the very end, with "Clean up" in the [README](README.md).

## Results

Write the graphics card and the size and rate of the screen in the first row.

| Check | Date | Build | Result | What you saw (with the printed line) | Finding ID |
| --- | --- | --- | --- | --- | --- |
| Graphics card, screen | | | | | |
| 1. A large photo looks clean | | | | | |
| 2. Moving a small photo is smooth | | | | | |
| 4. Smooth or exact pixels | | | | | |
