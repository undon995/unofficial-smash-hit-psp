@echo off
rem Builds SmashHitPSP.exe with the C# compiler included in Windows.
cd /d "%~dp0"
set RES=
if exist ..\psp\EBOOT.PBP set RES=/resource:..\psp\EBOOT.PBP,EBOOT.PBP
"%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /optimize+ /target:winexe /out:..\SmashHitPSP.exe %RES% /r:System.IO.Compression.dll /r:System.IO.Compression.FileSystem.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll Converter.cs
