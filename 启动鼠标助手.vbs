Option Explicit
Dim fs, launcher, shell
Set fs = CreateObject("Scripting.FileSystemObject")
Set shell = CreateObject("WScript.Shell")
' Build the shared launcher name without relying on the Windows ANSI code page.
launcher = fs.BuildPath(fs.GetParentFolderName(WScript.ScriptFullName), _
    ChrW(&H542F) & ChrW(&H52A8) & ChrW(&H52A9) & ChrW(&H624B) & ".vbs")
shell.Run """" & WScript.FullName & """ """ & launcher & """ --mouse", 1, False
