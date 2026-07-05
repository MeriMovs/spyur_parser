#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <regex>
#include <algorithm>
#include <thread>
#include <chrono>
#include <curl/curl.h>

const std::string URL  = "https://www.spyur.am";
const int p_count = 3;   // 
const char* OUTPUT = "res.csv";

int curlWrite(char* p, int sz, int n, std::string* res) {
    *res += std::string(p, sz * n);
    return sz * n;
}

std::string fetch(CURL* curl, const std::string& url) {
    std::string res;

    curl_easy_setopt(curl, CURLOPT_URL,           url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,  curlWrite);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA,      &res);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT,        20);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1);
    curl_easy_perform(curl);

    return res;
}

std::string stripTags(const std::string& s) {
    std::string r;
    bool in = false;
    for (auto c : s) {
        if (c == '<') {
            in = true;
        } else if (c == '>') {
            in = false;
        } else if (!in)  {
            r += c;
        }
    }
    return r;
}

std::string htmlDecode(std::string s) {
    const std::pair<const char*, const char*> ent[] = {
        {"&amp;","&"},{"&lt;","<"},{"&gt;",">"},{"&quot;","\""},
        {"&#39;","'"},{"&nbsp;"," "} ,{nullptr,nullptr}
    };
    for (int i = 0; ent[i].first; ++i) {
        std::string from = ent[i].first, to = ent[i].second;
        int p = 0;
        while ((p = s.find(from, p)) != std::string::npos) {
            s.replace(p, from.size(), to); p += to.size();
        }
    }
    return s;
}

std::string plainText(const std::string& html) {
    std::string s = stripTags(htmlDecode(html));
    for (char& c : s) {
        if (c=='\n'||c=='\r'||c=='\t') { c = ' '; }
    }
    return s;
}

std::vector<std::string> extractLinks(const std::string& html) {
    std::vector<std::string> urls;
    const std::regex re(R"(href="(/ru/companies/[^/?#"]+/\d+))");
    for (std::sregex_iterator it(html.begin(), html.end(), re), end; it != end; ++it) {
        urls.push_back((*it)[1].str());
    }
    return urls;
}

std::string extractName(const std::string& html) {
    std::smatch m;
    if (std::regex_search(html, m, std::regex(R"(<h1[^>]*>([\s\S]*?)</h1>)", std::regex::icase)))
        return plainText(m[1].str());
    if (std::regex_search(html, m, std::regex(R"(<title>([\s\S]*?)</title>)", std::regex::icase))) {
        std::string t = plainText(m[1].str());
        auto p = t.find(" - ");
        return p != std::string::npos ? t.substr(0, p) : t;
    }
    return "";
}


std::string extractDirector(const std::string& html) {
    std::string text = plainText(html);

    const std::string kw = "директор";
    int pos = 0;
    while ((pos = text.find(kw, pos)) != std::string::npos) {
        int next = pos + kw.size();
        unsigned char c = next < text.size() ? (unsigned char)text[next] : 0;
        if (c < 0x80) break;
        pos = next;
    }
    if (pos == std::string::npos) return "";

    int lo = pos > 100 ? pos - 100 : 0;
    std::string before = text.substr(lo, pos - lo);

    while (!before.empty() && (before.back()==' '||before.back()==','||before.back()==':'))
        before.pop_back();

    if (before.size() > 90) { // 90 - ФИО
        int cut = before.rfind(' ', before.size() - 30);
        if (cut != std::string::npos) before = before.substr(cut + 1);
    }

    return before;
}


std::string extractPhones(const std::string& html) {
    std::string r;
    const std::regex re(R"(href=["]tel:([^"]+)["])");
    for (std::sregex_iterator it(html.begin(), html.end(), re), end; it != end; ++it) {
        std::string p = (*it)[1].str();
        if (p == "113" || p.size() < 5) continue;
        if (!r.empty()) r += "; ";
        r += p;
    }
    return r;
}

std::string extractAddress(const std::string& html) {
    std::string text = plainText(html);
    int pos = text.find("Армения");
    if (pos == std::string::npos) return "";

    std::string s = text.substr(pos, std::min<int>(200, text.size() - pos));

    int p = s.find('(');
    if (p != std::string::npos) s = s.substr(0, p);
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}


std::string csvEscape(const std::string& s) {
    if (s.find_first_of(",\"\n\r") == std::string::npos) return s;
    std::string r = "\"";
    for (char c : s) { if (c=='"') r+='"'; r+=c; }
    return r + '"';
}

int main() {
    CURL* curl = curl_easy_init();
    if (!curl) { 
        std::cerr << "fail" << std::endl; 
        return 1; 
    }

    std::vector<std::string> companyUrls;
    for (int page = 1; page <= p_count; ++page) {
        std::string url = URL + "/ru/yellow_pages-" + std::to_string(page) + "/yp/2639203371/";
        auto links = extractLinks(fetch(curl, url));
        companyUrls.insert(companyUrls.end(), links.begin(), links.end());
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }

    std::sort(companyUrls.begin(), companyUrls.end());
    companyUrls.erase(std::unique(companyUrls.begin(), companyUrls.end()), companyUrls.end());

    std::ofstream csv(OUTPUT);
    if (!csv) { 
        std::cerr << "fail_2 " << std::endl;
        return 1;
    }
    csv << "\xEF\xBB\xBF";
    csv << "Название,Директор,Телефоны,Адрес\n";

    int total = (int)companyUrls.size();
    for (int i = 0; i < total; ++i) {
        std::string url  = URL + companyUrls[i];
        std::cout << "[" << i+1 << "/" << total << "] " << url << "\n";
        std::string html = fetch(curl, url);
        if (html.empty()) { continue; }

        csv << csvEscape(extractName(html))     << ","
            << csvEscape(extractDirector(html)) << ","
            << csvEscape(extractPhones(html))   << ","
            << csvEscape(extractAddress(html))  << "\n";

        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    }

    csv.close();
    curl_easy_cleanup(curl);
    std::cout << "Done -> " << OUTPUT << "\n";
    return 0;
}
