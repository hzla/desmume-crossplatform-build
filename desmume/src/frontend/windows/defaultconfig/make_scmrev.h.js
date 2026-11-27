var files = new ActiveXObject("Scripting.FileSystemObject");
var output = files.CreateTextFile("./defaultconfig/scmrev.h", true);
output.WriteLine("#define SCM_REV_STR \"0\"");
output.WriteLine("#define SCM_DESC_STR \"Source release\"");
output.WriteLine("#define SCM_BRANCH_STR \"unknown\"");
output.WriteLine("#define SCM_IS_MASTER 0");
output.Close();
