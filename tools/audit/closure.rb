require 'json'
d = ARGV[0]
iv=->(o,n){o.instance_variable_get("@#{n}")}
S = JSON.parse(File.read(ARGV[1] || "build/audit/scope.json"))
types = mload(d+"types.dat"); puts "types: " + types.values.uniq.map{|t| iv[t,:id]}.uniq.join(",")
sp = mload(d+"species.dat"); mv = mload(d+"moves.dat"); tr = mload(d+"trainers.dat")
enc = mload(d+"encounters.dat")
species = Hash.new{|h,k| h[k]=[]}
enc.values.select{|e| S.include?(iv[e,:map])}.each{|e| iv[e,:types].each{|k,v| v.each{|s| species[s[1]] << "enc#{iv[e,:map]}"}}}
trainer_refs = []
S.each{|id| m=mload(d+format("Map%03d.rxdata",id)); iv[m,:events].each_value{|e| iv[e,:pages].each{|pg| iv[pg,:list].each{|c|
  ps = iv[c,:parameters]; s = (iv[c,:code]==111 && ps[0]==12) ? ps[1] : ([355,655].include?(iv[c,:code]) ? ps[0] : nil)
  next unless s.is_a?(String)
  s.scan(/pbTrainerBattle\w*\(\s*(?:PBTrainers::|:)?(\w+)\s*,\s*"([^"]+)"\s*,\s*_I\(".*?"\)\s*,\s*\w+\s*,\s*(\d+)/){|a,b,c| trainer_refs << [a.to_sym,b,(c||0).to_i,id]}
  s.scan(/pbAddPokemon\w*\(\s*:(\w+)/){|a| species[a[0].to_sym] << "gift#{id}"}
  s.scan(/pbWildBattle\w*\(\s*:(\w+)/){|a| species[a[0].to_sym] << "static#{id}"}
}}}}
trainer_refs.uniq!
puts "trainer battles referenced: #{trainer_refs.size}"
fus = 0; missing=[]
trainer_refs.each{|tt,name,ver,map|
  t = tr.values.find{|x| iv[x,:trainer_type]==tt && iv[x,:real_name]==name && iv[x,:version]==ver} || tr.values.find{|x| iv[x,:trainer_type]==tt && iv[x,:real_name]==name}
  (missing << [tt,name]; next) unless t
  iv[t,:pokemon].each{|pk| s=pk[:species]; species[s] << "tr#{map}"; fus+=1 if s.to_s =~ /\AB\d+H\d+\z/ }
}
puts "trainer mons that are fusions: #{fus}; missing trainers: #{missing.inspect}"
bases = {}
species.keys.each{|s|
  if s.to_s =~ /\AB(\d+)H(\d+)\z/ then bases[$1.to_i]=1; bases[$2.to_i]=1
  else x = sp[s]; bases[iv[x,:id_number]] = 1 if x end }
nums = bases.keys.sort
puts "referenced species/fusions: #{species.size}; base dex numbers needed: #{nums.size}; non-Gen1: #{nums.select{|n| n>151}.map{|n| iv[sp[n],:id]}.inspect}"
moves = {}
species.keys.each{|s| ids = s.to_s =~ /\AB(\d+)H(\d+)\z/ ? [$1.to_i,$2.to_i] : [iv[sp[s],:id_number]]; ids.each{|i| next unless sp[i]; iv[sp[i],:moves].each{|lv,m| moves[m]=1 if lv<=20}} }
tr.values.each{|t| } 
fc = moves.keys.map{|m| iv[mv[m],:function_code]}.uniq
puts "moves learnable <=L20 by in-scope species: #{moves.size}, distinct function codes #{fc.size}"
allfc = mv.values.map{|m| iv[m,:function_code]}.uniq.size
puts "all moves distinct function codes #{allfc}"
