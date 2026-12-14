#pragma once
#include <string>
#include <algorithm>
namespace b603 {
inline bool payload(const std::string& s){return s.size()>=2&&s.size()<=32&&s.size()%2==0&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='A'&&c<='F');});}
inline bool queued(const std::string& s){const std::string prefix="{\"ok\":true,\"code\":\"WAITING_FOR_DESTINATION\",\"id\":\"pending-"; if(s.size()<=prefix.size()+2||s.compare(0,prefix.size(),prefix)!=0||s.compare(s.size()-2,2,"\"}")!=0)return false;return std::all_of(s.begin()+prefix.size(),s.end()-2,[](char c){return c>='0'&&c<='9';});}
}
