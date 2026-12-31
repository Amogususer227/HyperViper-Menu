// SPDX-License-Identifier: GPL-3.0-or-later
// Gets newer versions of this launcher, which has the menu inside. The published file is one line, its signature and
// then the new launcher:   HyperViperSteam <order> <size> <sha256>
// The order says which one is newer. People see the build number, which is inside the launcher and the same as the headset's.
// Only a file signed with HyperViper's own key is ever used, and never an older one than this.
using System;
using System.IO;
using System.Linq;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace HyperViper.Steam
{
    public sealed class Update { public Version Version; public string Build; public byte[] Launcher; }

    public sealed class Updater
    {
        const int Most = 20 << 20;
        readonly string address; readonly byte[] key; public readonly Version Mine;
        // `key` is the public key: X and Y, 32 bytes each
        public Updater(string address, byte[] key, Version mine) { this.address = address; this.key = key; Mine = new Version(mine.Major, mine.Minor); }

        // The newest version, or null if this is it
        public Update Ask()
        {
            if (address == "") throw new IOException("This copy doesn't know where to look for updates.");
            var newest = Read(First(Most, 3000, Current(address), address));
            return newest.Version > Mine ? newest : null;
        }
        public Update Read(byte[] all)
        {
            int first = Line(all, 0), second = Line(all, first + 1);
            string line = Encoding.ASCII.GetString(all, 0, first), signature = Encoding.ASCII.GetString(all, first + 1, second - first - 1);
            if (!Signed(Encoding.ASCII.GetBytes(line), signature)) throw new IOException("Blocked: that isn't a real HyperViper update.");
            var m = Regex.Match(line, @"\AHyperViperSteam (\d{1,4}\.\d{1,4}) (\d{1,9}) ([0-9a-f]{64})\z");
            if (!m.Success) throw new IOException("Blocked: that update isn't for this launcher.");
            var launcher = all.Skip(second + 1).ToArray();
            using (var sha = SHA256.Create())
                if (launcher.Length != int.Parse(m.Groups[2].Value) || BitConverter.ToString(sha.ComputeHash(launcher)).Replace("-", "").ToLowerInvariant() != m.Groups[3].Value) throw new IOException("The download was damaged. Try again.");
            return new Update { Version = new Version(m.Groups[1].Value), Build = BuildIn(Encoding.GetEncoding(28591).GetString(launcher)), Launcher = launcher };
        }
        public static string BuildIn(string text) { var m = Regex.Match(text, "HyperViperBuild:([0-9a-f]{7})\n"); return m.Success ? m.Groups[1].Value : "?"; }
        static int Line(byte[] all, int from)
        {
            for (int i = from; i < Math.Min(all.Length, from + 1000); i++) if (all[i] == '\n') return i;
            throw new IOException("The update couldn't be read.");
        }
        bool Signed(byte[] line, string signature)
        {
            try
            {
                byte[] header = { 0x45, 0x43, 0x53, 0x31, 32, 0, 0, 0 };  // how Windows marks a P-256 public key
                using (var k = CngKey.Import(header.Concat(key).ToArray(), CngKeyBlobFormat.EccPublicBlob)) using (var e = new ECDsaCng(k) { HashAlgorithm = CngAlgorithm.Sha256 })
                    return e.VerifyData(line, Plain(Convert.FromBase64String(signature)));
            }
            catch (Exception) { return false; }
        }
        // The signature is two numbers, wrapped up. Windows wants them as 32 bytes each.
        static byte[] Plain(byte[] der)
        {
            var both = new byte[64]; int at = 2;
            if (der[0] != 0x30 || der[1] != der.Length - 2) throw new FormatException();
            for (int i = 0; i < 2; i++)
            {
                if (der[at] != 2) throw new FormatException();
                var n = der.Skip(at + 2).Take(der[at + 1]).SkipWhile(b => b == 0).ToArray(); at += 2 + der[at + 1];
                n.CopyTo(both, 32 * i + 32 - n.Length);
            }
            if (at != der.Length) throw new FormatException();
            return both;
        }

        // GitHub's files can be 5 minutes late, which looks like "no update". Its list of branches never is.
        static string Current(string url)
        {
            var m = Regex.Match(url, @"\A(https://raw\.githubusercontent\.com/)([^/]+/[^/]+)/([^/]+)/(.+)\z");
            if (!m.Success) return url;
            try
            {
                string list = Encoding.UTF8.GetString(Get("https://github.com/" + m.Groups[2].Value + ".git/info/refs?service=git-upload-pack", 1 << 20));
                var commit = Regex.Match(list, "[0-9a-f]{4}([0-9a-f]{40}) refs/heads/" + Regex.Escape(m.Groups[3].Value) + "\n");
                if (commit.Success) return m.Groups[1].Value + m.Groups[2].Value + "/" + commit.Groups[1].Value + "/" + m.Groups[4].Value;
            }
            catch (IOException) { }  // the normal address still works, just a little late
            return url;
        }
        // Right after a build comes out, GitHub can say 404 for its new address for a while, but the normal one works
        public static byte[] First(int most, int wait, params string[] urls)
        {
            IOException why = null;
            for (int round = 0; round < 2; round++)
            {
                if (round > 0) System.Threading.Thread.Sleep(wait);
                foreach (var url in urls)
                    try { return Get(url, most); } catch (IOException e) { why = e; }
            }
            throw why;
        }
        static byte[] Get(string url, int most)
        {
            ServicePointManager.SecurityProtocol |= (SecurityProtocolType)3072;  // TLS 1.2
            try
            {
                var ask = (HttpWebRequest)WebRequest.Create(url); ask.UserAgent = "HyperViper-Launcher"; ask.Timeout = ask.ReadWriteTimeout = 15000;
                using (var answer = ask.GetResponse()) using (var from = answer.GetResponseStream()) using (var to = new MemoryStream())
                {
                    var part = new byte[65536]; int n;
                    while ((n = from.Read(part, 0, part.Length)) > 0) { to.Write(part, 0, n); if (to.Length > most) throw new IOException("That update is too big."); }
                    return to.ToArray();
                }
            }
            catch (WebException e)
            {
                bool none = (e.Response as HttpWebResponse)?.StatusCode == HttpStatusCode.NotFound;
                throw new IOException(none ? "There are no updates yet." : "Couldn't look for updates. Check your internet and try again.");
            }
        }

        // Windows lets a running program be renamed but not replaced, so the old one steps aside
        public static void Replace(string file, byte[] with)
        {
            string part = file + ".new", old = file + ".old";
            File.WriteAllBytes(part, with);
            if (File.Exists(old)) File.Delete(old);
            File.Move(file, old);
            try { File.Move(part, file); } catch (Exception) { File.Move(old, file); throw; }
        }
        public static bool CleanUp(string file)
        {
            try { File.Delete(file + ".old"); return true; } catch (IOException) { return false; } catch (UnauthorizedAccessException) { return false; }
        }
    }
}
