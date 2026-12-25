using DocumentFormat.OpenXml.Packaging;
using DocumentFormat.OpenXml.Validation;
foreach (var f in args) {
    using var d = SpreadsheetDocument.Open(f, false);
    var e = new OpenXmlValidator(DocumentFormat.OpenXml.FileFormatVersions.Microsoft365).Validate(d).Take(20).ToList();
    Console.WriteLine($"{Path.GetFileName(f)}: {e.Count} problems");
    foreach (var x in e) Console.WriteLine($"  {x.Part?.Uri} {x.Path?.XPath}: {x.Description}");
}
