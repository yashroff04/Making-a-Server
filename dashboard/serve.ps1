# Serve the dashboard at http://localhost:8080
# Open in browser after this starts.
Set-Location -Path $PSScriptRoot
python -m http.server 8080
