Option Explicit
Dim shell, fs, project, python, command
Set shell = CreateObject("WScript.Shell")
Set fs = CreateObject("Scripting.FileSystemObject")
project = fs.GetParentFolderName(WScript.ScriptFullName)
python = "D:\env\python\pythonw.exe"
If Not fs.FileExists(python) Then
    shell.Popup "Python runtime not found: " & python, 0, "Gamepad Assistant", 16
    WScript.Quit 1
End If
shell.Environment("Process")("PYTHONPATH") = fs.BuildPath(project, "python") & ";" & shell.Environment("Process")("PYTHONPATH")
Dim sdkFile, stream, sdkBin, dll
sdkFile = fs.BuildPath(project, "runtime_deps\tensorrt-bin.txt")
If fs.FileExists(sdkFile) Then
    Set stream = fs.OpenTextFile(sdkFile, 1, False, -1)
    sdkBin = Trim(stream.ReadLine)
    stream.Close
    For Each dll In Array("nvinfer_10.dll", "nvinfer_plugin_10.dll")
        If Not fs.FileExists(fs.BuildPath(sdkBin, dll)) Then
            shell.Popup "TensorRT runtime not found: " & sdkBin & "\" & dll, 0, "Gamepad Assistant", 16
            WScript.Quit 1
        End If
    Next
    shell.Environment("Process")("PATH") = sdkBin & ";" & shell.Environment("Process")("PATH")
End If
shell.CurrentDirectory = project
command = """" & python & """ -m desktop_app.gui --root """ & project & """"
If WScript.Arguments.Count > 0 Then
    If WScript.Arguments(0) = "--mouse" Then command = command & " --mouse"
End If
' pythonw already avoids a console. SW_HIDE also hides the first GUI window.
shell.Run command, 1, False
