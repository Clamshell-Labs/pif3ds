require 'json'
D = ARGV[0]
iv=->(o,n){o.instance_variable_get("@#{n}")}
mi = mload(D+"MapInfos.rxdata")
conns = mload(D+"map_connections.dat") rescue nil
out = {}
Dir[D+"Map[0-9][0-9][0-9].rxdata"].each do |f|
  id = f[/Map(\d+)/,1].to_i
  m = mload(f)
  codes = Hash.new(0); xfers = []; scripts = []; npages=0
  evs = iv[m,:events] || {}
  evs.each_value do |ev|
    (iv[ev,:pages]||[]).each do |pg|
      npages+=1
      (iv[pg,:list]||[]).each do |c|
        code = iv[c,:code]; par = iv[c,:parameters]
        codes[code]+=1
        xfers << par[1] if code==201 && par[0]==0
        scripts << par[0].to_s if [355,655].include?(code)
        scripts << "COND:"+par[1].to_s if code==111 && par[0]==12
      end
      (iv[iv[pg,:move_route],:list]||[]).each{|c| codes["mr#{iv[c,:code]}"]+=1 } if iv[pg,:move_route]
    end
  end
  out[id] = {name: iv[mi[id],:name], w: iv[m,:width], h: iv[m,:height], tileset: iv[m,:tileset_id],
    bgm: (iv[iv[m,:bgm],:name] rescue nil), events: evs.size, pages: npages, codes: codes, xfers: xfers.uniq, scripts: scripts,
    enc: (iv[m,:encounter_list]||[]).size}
end
File.write(ARGV[1], JSON.generate({maps: out, conns: conns}))
puts "maps #{out.size}; conns class #{conns.class} #{conns.respond_to?(:size) ? conns.size : ''}"
