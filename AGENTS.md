---
description: Local MSVC build throttling and safe build practices for Edgecase on 16-thread / 16 GB Windows machines
---

# Edgecase Workspace Rules

## Local Windows MSVC Build Throttling (Mandatory)

On this machine (16 logical CPUs, 16 GB RAM), unbounded parallel MSVC builds starve RAM into swap and freeze the desktop. Follow these rules for **every** local `cmake --build` invocation:

1. **Never combine `/MP` with MSBuild parallelism:**
   - Do **not** add bare `/MP` to `CMakeLists.txt` or pass `/MP` alongside `--parallel` or `/m`.
   - Do **not** run unbounded `cmake --build ... --parallel` or `/m` (without a cap).
2. **Cap compiler workers globally to 2 at `BelowNormal` priority:**
   - Run local MSVC builds via `Start-Process` with `/m:2 /p:CL_MPCount=2 /p:UseMultiToolTask=true /p:EnforceProcessCountAcrossBuilds=true` and `BelowNormal` CPU priority:
     ```powershell
     $p = Start-Process -FilePath "cmake" -ArgumentList @(
         "--build", "d:\EDGECASE\build", "--config", "Release",
         "--", "/m:2", "/p:CL_MPCount=2", "/p:UseMultiToolTask=true", "/p:EnforceProcessCountAcrossBuilds=true"
     ) -NoNewWindow -PassThru
     $null = $p.Handle  # Required in Windows PowerShell 5.1 so $p.ExitCode populates
     try { $p.PriorityClass = [System.Diagnostics.ProcessPriorityClass]::BelowNormal } catch {}
     $p.WaitForExit()
     if ($p.ExitCode -ne 0) { exit $p.ExitCode }
     ```
3. **Avoid redundant full rebuilds across configs:**
   - Keep `build/` (`STUDIO=ON`) and `build/player` (`STUDIO=OFF`) separate, and run them sequentially (never concurrently).
   - For `build/player`, build only the targets affected by `EDGECASE_ENABLE_STUDIO` (`edgecase_app`, `edgecase_app_helpers_tests`, `edgecase_lab_tests`) when verifying `STUDIO=OFF` parity unless a clean full player build is required.
