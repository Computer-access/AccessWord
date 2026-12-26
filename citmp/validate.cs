using DocumentFormat.OpenXml.Packaging;
using DocumentFormat.OpenXml.Validation;
foreach (var f in args) {
    try {
        using OpenXmlPackage d = f.EndsWith("xlsx") ? SpreadsheetDocument.Open(f, false) : f.EndsWith("docx") ? WordprocessingDocument.Open(f, false) : PresentationDocument.Open(f, false);
        var e = new OpenXmlValidator(DocumentFormat.OpenXml.FileFormatVersions.Microsoft365).Validate(d).ToList();
        Console.WriteLine($"{Path.GetFileName(f)}: {e.Count} problems");
        foreach (var x in e.GroupBy(x => x.Part?.Uri + " " + x.Description).Take(12)) Console.WriteLine($"  {x.Count()}x {x.First().Path?.XPath}: {x.Key}");
    } catch (Exception x) { Console.WriteLine($"{Path.GetFileName(f)}: cannot be opened: {x.Message}"); }
}
