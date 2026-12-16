$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force -Path "ext/imgui" | Out-Null
New-Item -ItemType Directory -Force -Path "ext/minhook" | Out-Null

Write-Host "Downloading Dear ImGui..." -ForegroundColor Cyan
$imguiZip = "ext/imgui.zip"
Invoke-WebRequest -Uri "https://github.com/ocornut/imgui/archive/refs/tags/v1.91.6.zip" -OutFile $imguiZip
Expand-Archive -Path $imguiZip -DestinationPath "ext/imgui_tmp" -Force
Copy-Item "ext/imgui_tmp/imgui-1.91.6/*.h" "ext/imgui/" -Force
Copy-Item "ext/imgui_tmp/imgui-1.91.6/*.cpp" "ext/imgui/" -Force
Copy-Item "ext/imgui_tmp/imgui-1.91.6/backends/imgui_impl_win32.*" "ext/imgui/" -Force
Copy-Item "ext/imgui_tmp/imgui-1.91.6/backends/imgui_impl_dx11.*" "ext/imgui/" -Force
Remove-Item -Recurse -Force "ext/imgui_tmp", $imguiZip

Write-Host "Downloading MinHook..." -ForegroundColor Cyan
$mhZip = "ext/minhook.zip"
Invoke-WebRequest -Uri "https://github.com/TsudaKageyu/minhook/archive/refs/tags/v1.3.3.zip" -OutFile $mhZip
Expand-Archive -Path $mhZip -DestinationPath "ext/mh_tmp" -Force
Copy-Item -Recurse "ext/mh_tmp/minhook-1.3.3/include" "ext/minhook/" -Force
Copy-Item -Recurse "ext/mh_tmp/minhook-1.3.3/src" "ext/minhook/" -Force
Remove-Item -Recurse -Force "ext/mh_tmp", $mhZip

Write-Host "Klaar! Open nu SiegeThrowbackInternal.sln in Visual Studio 2022." -ForegroundColor Green
